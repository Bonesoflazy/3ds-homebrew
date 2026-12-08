// The worker thread: loads or generates chunks, lights them and meshes their sections, nearest first (world.c
// hands out the jobs). The pattern is the one Craftus Reloaded uses on real hardware: APT_SetAppCpuTimeLimit(30)
// lends the app 30% of the system core (core 1) on an old 3DS, and the worker runs there at one priority above
// the main thread (core 2 on a New 3DS). If that thread can't be made, it runs on core 0 below the main thread.
#include <stdlib.h>
#include <string.h>
#include "game.h"

#define JOBS_IN  24
#define JOBS_OUT 64
#define WORKER_QUADS 6144

static Job s_in[JOBS_IN], s_out[JOBS_OUT];
static int s_inHead, s_inCount, s_outHead, s_outCount;
static LightLock s_lock;
static LightEvent s_wake;
static Thread s_thread;
static volatile bool s_quit;
static volatile int s_running;           // jobs taken but not finished
static Vertex* s_scratch;

static void run(Job* j)
{
	switch (j->type) {
	case JOB_LOAD:
		j->loaded = load_chunk(j->c);
		if (!j->loaded) gen_chunk(j->c);
		break;
	case JOB_LIGHT:
		light_chunk(j->c);
		break;
	case JOB_MESH: {
		MeshOut out;
		mesh_section(j->c, j->sy, &out, s_scratch, WORKER_QUADS);
		memcpy(j->conn, out.conn, 6);
		int total = out.quads[0] + out.quads[1] + out.quads[2];
		j->verts = total ? malloc(sizeof(Vertex) * 4 * total) : NULL;
		Vertex* w = j->verts;
		for (int p = 0; p < 3; p++) {
			j->quads[p] = (total && !j->verts) ? 0 : out.quads[p];
			if (w && out.quads[p]) { memcpy(w, out.v[p], sizeof(Vertex) * 4 * out.quads[p]); w += 4 * out.quads[p]; }
		}
		break;
	}
	}
}

static void thread_main(void* arg)
{
	(void)arg;
	while (!s_quit) {
		Job j;
		bool got = false;
		LightLock_Lock(&s_lock);
		if (s_inCount > 0) {
			j = s_in[s_inHead];
			s_inHead = (s_inHead + 1) % JOBS_IN;
			s_inCount--;
			s_running++;
			got = true;
		}
		LightLock_Unlock(&s_lock);
		if (!got) { LightEvent_Wait(&s_wake); continue; }

		run(&j);

		for (;;) {                                    // hand the result back (wait if the main thread is behind)
			LightLock_Lock(&s_lock);
			bool done = s_outCount < JOBS_OUT;
			if (done) {
				s_out[(s_outHead + s_outCount) % JOBS_OUT] = j;
				s_outCount++;
				s_running--;
			}
			LightLock_Unlock(&s_lock);
			if (done || s_quit) break;
			svcSleepThread(2000000);
		}
	}
}

void worker_start(void)
{
	LightLock_Init(&s_lock);
	LightEvent_Init(&s_wake, RESET_ONESHOT);
	s_scratch = malloc(sizeof(Vertex) * 4 * WORKER_QUADS * 3);
	s_quit = false;
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	bool n3ds = false;
	APT_CheckNew3DS(&n3ds);
	if (R_SUCCEEDED(APT_SetAppCpuTimeLimit(30)))
		s_thread = threadCreate(thread_main, NULL, 64 * 1024, prio - 1, n3ds ? 2 : 1, false);
	if (!s_thread) s_thread = threadCreate(thread_main, NULL, 64 * 1024, prio + 1, -2, false);
}

void worker_stop(void)
{
	if (!s_thread) return;
	s_quit = true;
	LightEvent_Signal(&s_wake);
	threadJoin(s_thread, U64_MAX);
	threadFree(s_thread);
	s_thread = NULL;
	// Jobs never started: give their chunks back as if they had finished (world_shutdown saves what's loaded).
	while (s_inCount > 0) {
		Job j = s_in[s_inHead];
		s_inHead = (s_inHead + 1) % JOBS_IN;
		s_inCount--;
		j.verts = NULL;
		j.quads[0] = j.quads[1] = j.quads[2] = 0;
		if (j.type == JOB_LOAD) j.c->state = CH_FREE;
	}
	free(s_scratch);
	s_scratch = NULL;
}

bool worker_push(const Job* j)
{
	LightLock_Lock(&s_lock);
	bool ok = s_inCount < JOBS_IN;
	if (ok) { s_in[(s_inHead + s_inCount) % JOBS_IN] = *j; s_inCount++; }
	LightLock_Unlock(&s_lock);
	if (ok) LightEvent_Signal(&s_wake);
	return ok;
}

bool worker_pop(Job* j)
{
	LightLock_Lock(&s_lock);
	bool ok = s_outCount > 0;
	if (ok) { *j = s_out[s_outHead]; s_outHead = (s_outHead + 1) % JOBS_OUT; s_outCount--; }
	LightLock_Unlock(&s_lock);
	return ok;
}

int worker_pending(void) { return s_inCount + s_running; }
