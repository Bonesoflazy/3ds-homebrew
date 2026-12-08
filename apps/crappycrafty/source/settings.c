// romfs:/settings.txt, then sdmc:/3ds/crappycrafty/settings.txt (if there) over it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

Settings settings;

static bool on(const char* v) { return !strcmp(v, "on") || !strcmp(v, "yes") || !strcmp(v, "true"); }

static void key(const char* k, char* v)
{
	if (!strcmp(k, "render_distance")) settings.radius = atoi(v);
	else if (!strcmp(k, "frame_rate")) settings.frame_rate = atoi(v) >= 45 ? 60 : 30;
	else if (!strcmp(k, "fov")) settings.fov = clampf((float)atof(v), 40.0f, 100.0f);
	else if (!strcmp(k, "look_speed")) settings.look_speed = clampf((float)atof(v), 0.3f, 10.0f);
	else if (!strcmp(k, "touch_look")) settings.touch_speed = clampf((float)atof(v), 0.001f, 0.1f);
	else if (!strcmp(k, "invert_look")) settings.invert_y = on(v);
	else if (!strcmp(k, "auto_jump")) settings.auto_jump = on(v);
	else if (!strcmp(k, "music_volume")) settings.music_volume = clampf((float)atof(v), 0, 1);
	else if (!strcmp(k, "ambient_volume")) settings.ambient_volume = clampf((float)atof(v), 0, 1);
	else if (!strcmp(k, "sound_volume")) settings.sound_volume = clampf((float)atof(v), 0, 1);
	else if (!strcmp(k, "music_first")) settings.music_first = clampf((float)atof(v), 0, 600);
	else if (!strcmp(k, "music_gap")) {
		float a = 0, b = 0;
		int n = sscanf(v, "%f %f", &a, &b);
		if (n >= 1) settings.music_gap_min = clampf(a, 0, 600);
		settings.music_gap_max = n >= 2 ? clampf(b, settings.music_gap_min, 600) : settings.music_gap_min;
	}
	else if (!strcmp(k, "world")) {
		char* s = v;
		int n = 0;
		for (; *s && n < 31; s++)                                  // a folder name: letters, numbers, - and _
			if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_')
				settings.world[n++] = *s;
		settings.world[n] = '\0';
	}
}

void settings_load(void)
{
	settings = (Settings){ .radius = 4, .look_speed = 2.6f, .touch_speed = 0.012f, .invert_y = false,
	                       .auto_jump = true, .frame_rate = 30, .fov = 70.0f,
	                       .music_volume = 0.7f, .ambient_volume = 0.8f, .sound_volume = 1.0f,
	                       .music_first = 10, .music_gap_min = 10, .music_gap_max = 20 };
	snprintf(settings.world, sizeof(settings.world), "world1");
	text_settings("romfs:/settings.txt", key);
	text_settings("sdmc:/3ds/crappycrafty/settings.txt", key);
	if (!settings.world[0]) snprintf(settings.world, sizeof(settings.world), "world1");
	if (settings.radius < 2) settings.radius = 2;
	if (settings.radius > MAX_RADIUS) settings.radius = MAX_RADIUS;
}
