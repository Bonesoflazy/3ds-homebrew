// CIA Receiver: installs .cia files sent from the PC over Wi-Fi, so a new build of a game reaches the HOME Menu
// without copying it with ftpd and installing it with FBI. Open it, leave it waiting, and on the PC run
// `make send` in a game's folder (or drop a .cia on tools\send_cia.bat). It installs and goes back to waiting; you
// start the game from the HOME Menu yourself.
//
// The PC side is the workspace's tools/send_cia.py. Protocol (little-endian), one file per TCP connection to PORT:
//   PC -> 3DS: "CIAR", version (1 byte, 1), name length (1 byte), file size (8 bytes), the name, the file
//   3DS -> PC: one line when it's done, "OK <title id> <name>\n" or "ERR <what went wrong>\n"
// Finding the 3DS: the PC broadcasts "ciarecv?" to UDP PORT and the 3DS answers "ciarecv!" (as the Homebrew
// Launcher's netloader does for 3dslink); or the PC is given the address shown on the screen.
//
// Patterns copied from hardware-tested code: the network setup, non-blocking sockets and the broadcast answer from
// devkitPro's 3ds-hbmenu (source/ui/netloader.c, source/network.c); the install (delete the old copy, then
// AM_StartCiaInstall, FSFILE_Write in chunks with FS_WRITE_FLUSH, AM_FinishCiaInstall) and where a title goes
// (SD or NAND) from Universal-Updater (source/utils/cia.cpp). Like FBI, it doesn't delete itself before
// installing a new copy of itself. The title ID comes from the CIA's own TMD (the file streams straight into the
// install, never stored on the SD card first).
//
// Emulator tests (the workspace's tools/emu.ps1 -Action quiet -App receiver): when sdmc:/3ds/receiver/autotest.txt
// exists (a line "installs N"), it logs to autotest.log, takes a screenshot after each install, and writes "end"
// after N of them.
#include <3ds.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define PORT         5055
#define SOC_SIZE     0x100000
#define CHUNK        0x40000          // 256 KB gathered before each write into the install
#define NAME_MAX_    200
#define IDLE_TIMEOUT 15000            // ms without data before giving up on a transfer
#define RETRY_MS     1000             // how often to try the network again while it's down
#define DIR          "sdmc:/3ds/receiver"

enum { NET_DOWN, IDLE, HEADER, RECEIVE };

static PrintConsole s_top, s_bot;
static u32* s_socBuf;
static bool s_socOn;
static int  s_udp = -1, s_listen = -1, s_data = -1;
static int  s_state = NET_DOWN;
static u64  s_retryAt;

// the transfer in progress
static u8   s_head[14 + 255];
static u32  s_headGot, s_headNeed;
static char s_name[NAME_MAX_ + 1];
static u64  s_size, s_got, s_written;
static u8*  s_chunk;
static u32  s_chunkLen;
static bool s_started;
static Handle s_cia;
static u64  s_title;
static FS_MediaType s_media;
static u64  s_lastData, s_startMs;

static u64  s_self;                   // this app's own title ID (0 when run as a .3dsx)
static int  s_installs;
static char s_status[64] = "";

// autotest
static FILE* s_log;
static int  s_autoWant;

// ---- small helpers -------------------------------------------------------------------------------------------

static void logf_(const char* fmt, ...)
{
	if (!s_log) return;
	char buf[160];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	fprintf(s_log, "%6d  %s\n", s_installs, buf);
	fflush(s_log);
}

static void history(const char* fmt, ...)
{
	char buf[120];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	time_t now = time(NULL);
	struct tm* t = localtime(&now);
	consoleSelect(&s_bot);
	printf("\x1b[37m%02d:%02d\x1b[0m %s\n", t ? t->tm_hour : 0, t ? t->tm_min : 0, buf);
	char plain[120];                       // the log without the colour codes
	int n = 0;
	for (const char* p = buf; *p && n < (int)sizeof(plain) - 1; p++) {
		if (*p == '\x1b') { while (*p && *p != 'm') p++; if (!*p) break; continue; }
		plain[n++] = *p;
	}
	plain[n] = '\0';
	logf_("%s", plain);
}

static bool set_nonblocking(int sock)
{
	int flags = fcntl(sock, F_GETFL);
	if (flags == -1) return false;
	return fcntl(sock, F_SETFL, flags | O_NONBLOCK) == 0;
}

static bool would_block(void)
{
	return errno == EAGAIN || errno == EWOULDBLOCK || errno == -EWOULDBLOCK || errno == -EAGAIN;
}

static u32 rd32(const u8* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24); }
static u32 be32(const u8* p) { return ((u32)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static u32 align64(u32 v) { return (v + 63) & ~63u; }

// The title ID from the start of a CIA: header, certificate chain, ticket, then the TMD, each padded to 64 bytes.
// The TMD starts with its signature (type, signature, padding), then its header, where the title ID is at 0x4C.
static bool cia_title_id(const u8* b, u32 n, u64* out)
{
	if (n < 0x20) return false;
	u32 off = align64(rd32(b)) + align64(rd32(b + 8)) + align64(rd32(b + 12));
	if (off + 4 > n) return false;
	u32 sig;
	switch (be32(b + off)) {
	case 0x10000: case 0x10003: sig = 0x200 + 0x3C; break;   // RSA-4096
	case 0x10001: case 0x10004: sig = 0x100 + 0x3C; break;   // RSA-2048
	case 0x10002: case 0x10005: sig = 0x3C + 0x40; break;    // ECDSA
	default: return false;
	}
	u32 at = off + 4 + sig + 0x4C;
	if (at + 8 > n) return false;
	*out = ((u64)be32(b + at) << 32) | be32(b + at + 4);
	return true;
}

// From Universal-Updater: DSiWare, system titles and DLP children go to NAND, everything else to the SD card.
static FS_MediaType title_media(u64 id)
{
	u16 platform = (u16)(id >> 48), category = (u16)(id >> 32);
	u8 variation = (u8)id;
	return platform == 0x0003 || (platform == 0x0004 && ((category & 0x8011) != 0 ||
	       (category == 0x0000 && variation == 0x02))) ? MEDIATYPE_NAND : MEDIATYPE_SD;
}

// From Universal-Updater: delete the installed copy first, if there is one.
static Result delete_previous(u64 id, FS_MediaType media)
{
	u32 count = 0, got = 0;
	Result res = AM_GetTitleCount(media, &count);
	if (R_FAILED(res)) return res;
	u64* ids = malloc((count ? count : 1) * sizeof(u64));
	if (!ids) return -1;
	res = AM_GetTitleList(&got, media, count, ids);
	if (R_SUCCEEDED(res))
		for (u32 i = 0; i < got; i++)
			if (ids[i] == id) { res = AM_DeleteTitle(media, id); break; }
	free(ids);
	return res;
}

// ---- screenshots (for emulator tests; as in I Just Hit My Head's input.c) ---------------------------------------

static void put_screen(u8* img, int imgw, gfxScreen_t scr, int w, int ox, int oy)
{
	u16 fw, fh;
	u8* fb = gfxGetFramebuffer(scr, GFX_LEFT, &fw, &fh);
	if (!fb) return;
	bool rgb565 = gfxGetScreenFormat(scr) == GSP_RGB565_OES;   // the text console draws in 16-bit colour
	for (int y = 0; y < 240; y++)
		for (int x = 0; x < w && x < fh; x++) {
			int i = x * fw + (fw - 1 - y);
			u8* d = img + ((oy + y) * imgw + ox + x) * 3;
			if (rgb565) {
				u16 c = ((const u16*)fb)[i];
				d[0] = (c & 0x1F) << 3; d[1] = ((c >> 5) & 0x3F) << 2; d[2] = (c >> 11) << 3;   // BMP: B, G, R
			} else {
				const u8* s = fb + i * 3;
				d[0] = s[0]; d[1] = s[1]; d[2] = s[2];
			}
		}
}

static void take_shot(const char* name)
{
	const int W = 400, H = 480;
	u8* img = calloc(W * H, 3);
	if (!img) return;
	put_screen(img, W, GFX_TOP, 400, 0, 0);
	put_screen(img, W, GFX_BOTTOM, 320, 40, 240);
	char path[64];
	snprintf(path, sizeof(path), DIR "/shots/%s.bmp", name);
	FILE* f = fopen(path, "wb");
	if (f) {
		u8 h[54] = { 'B', 'M' };
		u32 data = W * H * 3, size = 54 + data;
		memcpy(h + 2, &size, 4);
		h[10] = 54; h[14] = 40;
		memcpy(h + 18, &W, 4);
		s32 negh = -H;
		memcpy(h + 22, &negh, 4);
		h[26] = 1; h[28] = 24;
		memcpy(h + 34, &data, 4);
		fwrite(h, 1, 54, f);
		fwrite(img, 1, data, f);
		fclose(f);
		logf_("shot %s", name);
	}
	free(img);
}

// ---- network ----------------------------------------------------------------------------------------------------

static void close_sock(int* s)
{
	if (*s >= 0) { close(*s); *s = -1; }
}

static void net_close(void)
{
	close_sock(&s_data);
	close_sock(&s_listen);
	close_sock(&s_udp);
}

// The UDP socket that answers "where are you" and the TCP socket that waits for files.
static bool net_open(void)
{
	if (gethostid() == 0) return false;   // no Wi-Fi
	struct sockaddr_in a;
	memset(&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(INADDR_ANY);
	a.sin_port = htons(PORT);

	s_udp = socket(AF_INET, SOCK_DGRAM, 0);
	if (s_udp < 0 || bind(s_udp, (struct sockaddr*)&a, sizeof(a)) < 0 || !set_nonblocking(s_udp)) goto fail;
	s_listen = socket(AF_INET, SOCK_STREAM, 0);
	if (s_listen < 0 || bind(s_listen, (struct sockaddr*)&a, sizeof(a)) < 0 || !set_nonblocking(s_listen) ||
	    listen(s_listen, 2) < 0) goto fail;
	return true;
fail:
	snprintf(s_status, sizeof(s_status), "network error %d, trying again", errno);
	net_close();
	return false;
}

static void reply(const char* fmt, ...)
{
	if (s_data < 0) return;
	char buf[160];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (n < 0) return;
	if (n > (int)sizeof(buf) - 1) n = sizeof(buf) - 1;
	int sent = 0;
	u64 until = osGetTime() + 2000;
	while (sent < n && osGetTime() < until) {
		int r = send(s_data, buf + sent, n - sent, 0);
		if (r > 0) sent += r;
		else if (r < 0 && !would_block()) break;
		else svcSleepThread(2000000);
	}
}

// A polite close, after the answer: say we're done sending, then wait (throwing away anything still arriving) for
// up to 2 s until the PC hangs up, which it does once it has read the answer. Closing at once either resets the
// connection while the PC's data is still coming, or (on a real 3DS, after a good install) let the answer get lost:
// the PC saw the connection close with no "OK".
static void polite_close(void)
{
	if (s_data < 0) return;
	shutdown(s_data, SHUT_WR);
	u64 until = osGetTime() + 2000;
	while (osGetTime() < until) {
		int n = recv(s_data, s_chunk, CHUNK, 0);
		if (n == 0 || (n < 0 && !would_block())) break;
		if (n < 0) { struct pollfd p = { .fd = s_data, .events = POLLIN }; poll(&p, 1, 5); }
	}
	close_sock(&s_data);
}

static void end_transfer(void)
{
	if (s_started) { AM_CancelCIAInstall(s_cia); s_started = false; }
	close_sock(&s_data);
	s_state = IDLE;
	aptSetHomeAllowed(true);
}

static void fail_transfer(const char* fmt, ...)
{
	char buf[120];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	reply("ERR %s\n", buf);
	polite_close();
	history("\x1b[31m%s: %s\x1b[0m", s_name[0] ? s_name : "a file", buf);
	snprintf(s_status, sizeof(s_status), "last one failed (see below)");
	end_transfer();
	s_installs++;
	if (s_log) {
		take_shot("failed");
		if (s_autoWant && s_installs >= s_autoWant) logf_("end");
	}
}

// Writes the gathered chunk into the install, starting the install with the first one.
static bool flush_chunk(void)
{
	if (!s_chunkLen) return true;
	if (!s_started) {
		if (!cia_title_id(s_chunk, s_chunkLen, &s_title)) { fail_transfer("not a .cia (no title ID found)"); return false; }
		s_media = title_media(s_title);
		if (s_title != s_self) {
			Result r = delete_previous(s_title, s_media);
			if (R_FAILED(r)) { fail_transfer("couldn't remove the old copy (%08lX)", r); return false; }
		}
		Result r = AM_StartCiaInstall(s_media, &s_cia);
		if (R_FAILED(r)) { fail_transfer("couldn't start installing (%08lX)", r); return false; }
		s_started = true;
	}
	u32 done = 0;
	Result r = FSFILE_Write(s_cia, &done, s_written, s_chunk, s_chunkLen, FS_WRITE_FLUSH);
	if (R_FAILED(r) || done != s_chunkLen) { fail_transfer("writing failed (%08lX)", r); return false; }
	s_written += s_chunkLen;
	s_chunkLen = 0;
	return true;
}

static void finish_install(void)
{
	Result r = AM_FinishCiaInstall(s_cia);
	s_started = false;
	if (R_FAILED(r)) { fail_transfer("the install didn't finish (%08lX)", r); return; }
	float secs = (osGetTime() - s_startMs) / 1000.0f;
	reply("OK %016llX %s\n", s_title, s_name);
	history("\x1b[32m%s\x1b[0m %.1f MB, %.1f s%s", s_name, s_size / 1048576.0f, secs,
	        s_title == s_self ? " (restart me)" : "");
	snprintf(s_status, sizeof(s_status), "installed %.40s", s_name);
	polite_close();
	s_state = IDLE;
	aptSetHomeAllowed(true);
	s_installs++;
	if (s_log) {
		char shot[24];
		snprintf(shot, sizeof(shot), "install%d", s_installs);
		take_shot(shot);
		if (s_autoWant && s_installs >= s_autoWant) logf_("end");
	}
}

static void net_update(void)
{
	u64 now = osGetTime();
	if (s_state == NET_DOWN) {
		if (now < s_retryAt) return;
		s_retryAt = now + RETRY_MS;
		if (net_open()) { s_state = IDLE; s_status[0] = '\0'; logf_("listening"); }
		return;
	}
	if (gethostid() == 0) {                 // Wi-Fi went away (switched off, or the lid was closed)
		if (s_state != IDLE) fail_transfer("Wi-Fi went away");
		net_close();
		s_state = NET_DOWN;
		return;
	}

	if (s_state == IDLE) {
		struct sockaddr_in from;
		socklen_t len = sizeof(from);
		char buf[32];
		int n = recvfrom(s_udp, buf, sizeof(buf), 0, (struct sockaddr*)&from, &len);
		if (n >= 8 && memcmp(buf, "ciarecv?", 8) == 0)
			sendto(s_udp, "ciarecv!", 8, 0, (struct sockaddr*)&from, sizeof(from));

		len = sizeof(from);
		int d = accept(s_listen, (struct sockaddr*)&from, &len);
		if (d < 0) {
			if (!would_block()) { net_close(); s_state = NET_DOWN; }
			return;
		}
		s_data = d;
		set_nonblocking(s_data);
		s_state = HEADER;
		s_headGot = 0;
		s_headNeed = 14;
		s_name[0] = '\0';
		s_got = s_written = 0;
		s_chunkLen = 0;
		s_started = false;
		s_lastData = s_startMs = now;
		aptSetHomeAllowed(false);       // leaving for the HOME Menu would cut the connection mid-install
		snprintf(s_status, sizeof(s_status), "receiving...");
		return;
	}

	// HEADER / RECEIVE: read for most of a frame, so the screen keeps moving.
	u64 until = now + 12;
	while (osGetTime() < until && (s_state == HEADER || s_state == RECEIVE)) {
		int n;
		if (s_state == HEADER) {
			n = recv(s_data, s_head + s_headGot, s_headNeed - s_headGot, 0);
		} else {
			u64 left = s_size - s_got;
			u32 room = CHUNK - s_chunkLen;
			n = recv(s_data, s_chunk + s_chunkLen, left < room ? (u32)left : room, 0);
		}
		if (n == 0) { fail_transfer("the PC stopped sending"); return; }
		if (n < 0) {
			if (!would_block()) { fail_transfer("connection error %d", errno); return; }
			if (osGetTime() - s_lastData > IDLE_TIMEOUT) { fail_transfer("nothing arrived for 15 s"); return; }
			struct pollfd p = { .fd = s_data, .events = POLLIN };
			poll(&p, 1, 2);
			continue;
		}
		s_lastData = osGetTime();
		if (s_state == HEADER) {
			s_headGot += n;
			if (s_headGot == 14 && s_headNeed == 14) {
				if (memcmp(s_head, "CIAR", 4) != 0 || s_head[4] != 1) { fail_transfer("not a CIA Receiver sender"); return; }
				s_headNeed = 14 + s_head[5];
				memcpy(&s_size, s_head + 6, 8);
				if (s_size < 0x40) { fail_transfer("file too small"); return; }
			}
			if (s_headGot == s_headNeed && s_headNeed > 14) {
				u32 nl = s_head[5] > NAME_MAX_ ? NAME_MAX_ : s_head[5];
				memcpy(s_name, s_head + 14, nl);
				s_name[nl] = '\0';
				for (u32 i = 0; i < nl; i++) if ((u8)s_name[i] < 32) s_name[i] = '?';
				s_state = RECEIVE;
				logf_("receiving %s (%llu bytes)", s_name, s_size);
			} else if (s_headGot == s_headNeed && s_headNeed == 14) {
				fail_transfer("no file name");
				return;
			}
		} else {
			s_chunkLen += n;
			s_got += n;
			if ((s_chunkLen == CHUNK || s_got == s_size) && !flush_chunk()) return;
			if (s_got == s_size) { finish_install(); return; }
		}
	}
}

// ---- screen ----------------------------------------------------------------------------------------------------

static void draw_top(void)
{
	consoleSelect(&s_top);
	printf("\x1b[1;1H\x1b[36m CIA Receiver\x1b[0m\x1b[K\n");
	printf(" Installs .cia files sent from the PC.\x1b[K\n\x1b[K\n");
	u32 ip = gethostid();
	if (s_state == NET_DOWN) {
		printf(" \x1b[33mWaiting for Wi-Fi...\x1b[0m\x1b[K\n");
		printf(" (turn it on, or check the connection)\x1b[K\n");
		printf(" %s\x1b[K\n\x1b[K\n", s_status);
	} else {
		printf(" This 3DS: \x1b[32m%lu.%lu.%lu.%lu\x1b[0m  port %d\x1b[K\n", ip & 0xFF, (ip >> 8) & 0xFF,
		       (ip >> 16) & 0xFF, (ip >> 24) & 0xFF, PORT);
		printf("\x1b[K\n On the PC, in a game's folder:\x1b[K\n");
		printf("   make send\x1b[K\n");
	}
	printf("\x1b[K\n");
	if (s_state == HEADER || s_state == RECEIVE) {
		printf(" Receiving \x1b[33m%.34s\x1b[0m\x1b[K\n", s_name[0] ? s_name : "...");
		int pct = s_size ? (int)(s_got * 100 / s_size) : 0;
		char bar[33];
		int fill = pct * 32 / 100;
		for (int i = 0; i < 32; i++) bar[i] = i < fill ? '#' : '-';
		bar[32] = '\0';
		printf(" [%s] %3d%%\x1b[K\n", bar, pct);
		printf(" %.1f / %.1f MB\x1b[K\n", s_got / 1048576.0f, s_size / 1048576.0f);
	} else {
		printf(" %s\x1b[K\n", s_state == IDLE ? "Waiting for a file." : "");
		printf(" %s\x1b[K\n\x1b[K\n", s_status);
	}
	printf("\x1b[K\n Installed games show up on the HOME Menu;\x1b[K\n start them from there.\x1b[K\n");
	printf("\x1b[28;1H START: back to the HOME Menu\x1b[K");
}

// ---- main -------------------------------------------------------------------------------------------------------

int main(void)
{
	gfxInitDefault();
	consoleInit(GFX_TOP, &s_top);
	consoleInit(GFX_BOTTOM, &s_bot);
	consoleSelect(&s_bot);
	printf("\x1b[36mInstalled this session:\x1b[0m\n");

	mkdir("sdmc:/3ds", 0777);
	FILE* at = fopen(DIR "/autotest.txt", "r");
	if (at) {
		char line[64];
		while (fgets(line, sizeof(line), at)) sscanf(line, "installs %d", &s_autoWant);
		fclose(at);
		mkdir(DIR, 0777);
		mkdir(DIR "/shots", 0777);
		rename(DIR "/autotest.txt", DIR "/autotest.ran");
		s_log = fopen(DIR "/autotest.log", "w");
		logf_("start, waiting for %d install(s)", s_autoWant);
	}

	bool ok = true;
	if (R_FAILED(amInit())) { snprintf(s_status, sizeof(s_status), "can't use the install service (am)"); ok = false; }
	APT_GetProgramID(&s_self);
	s_socBuf = memalign(0x1000, SOC_SIZE);
	s_chunk = malloc(CHUNK);
	if (ok && (!s_socBuf || !s_chunk)) { snprintf(s_status, sizeof(s_status), "out of memory"); ok = false; }
	if (ok && R_FAILED(socInit(s_socBuf, SOC_SIZE))) { snprintf(s_status, sizeof(s_status), "can't use the network (soc)"); ok = false; }
	s_socOn = ok;
	if (!ok) logf_("%s", s_status);

	while (aptMainLoop()) {
		hidScanInput();
		if (hidKeysDown() & KEY_START) break;
		if (s_socOn) net_update();
		draw_top();
		gfxFlushBuffers();
		gfxSwapBuffers();
		gspWaitForVBlank();
	}

	if (s_state == HEADER || s_state == RECEIVE) fail_transfer("CIA Receiver was closed");
	net_close();
	if (s_socOn) socExit();
	free(s_socBuf);
	free(s_chunk);
	amExit();
	if (s_log) fclose(s_log);
	gfxExit();
	return 0;
}
