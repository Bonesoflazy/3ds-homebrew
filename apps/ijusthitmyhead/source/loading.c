// The loading picture between dreams (the user's request, 2026-12-07). When a link has faded the dream out, the
// picture shows in the middle of the top screen for ui.txt's loading_hold seconds (1: room for longer loads later)
// while the next dream is built, then fades as the new dream fades in.
//
// The picture is a sprite sheet the user paints: gfx/loading.png, its frames side by side, all the same width
// (the sheet's width / loading_frames). The Makefile packs it into romfs/gfx/loading.t3x (tex3ds --atlas, so any
// size works). Each frame shows for loading_seconds, in turn, and the whole picture rocks smoothly side to side
// (a sine, loading_wobble degrees each way, loading_wobble_seconds for one rock there and back) around its middle.
// The first picture (the user's idea): the stranger's head looking down, covering his eyes with big black hands,
// then looking up a little, at you, with his hands behind his head.
#include <math.h>
#include "game.h"

static C2D_SpriteSheet s_sheet;
static C2D_Image       s_img;
static Tex3DS_SubTexture s_frame;

void loading_init(void)
{
	s_sheet = C2D_SpriteSheetLoad("romfs:/gfx/loading.t3x");
	if (!s_sheet) return;
	s_img = C2D_SpriteSheetGetImage(s_sheet, 0);
	C3D_TexSetFilter(s_img.tex, GPU_NEAREST, GPU_NEAREST);   // crisp pixels, like the world
}

void loading_exit(void)
{
	if (s_sheet) C2D_SpriteSheetFree(s_sheet);
	s_sheet = NULL;
}

float loading_hold(void) { return ui.loading && s_sheet ? ui.load_hold : 0.0f; }

u32 loading_back(u32 sky) { return ui.load_back_sky ? sky : ui.load_back; }

void loading_draw(float alpha, float t)
{
	if (!ui.loading || !s_sheet || alpha <= 0.01f) return;
	const Tex3DS_SubTexture* all = s_img.subtex;
	int n = ui.load_frames, f = (int)(t / ui.load_secs) % n;
	// One frame's slice of the sheet (tex3ds keeps a lone picture upright: top > bottom, left < right).
	s_frame = *all;
	s_frame.width = all->width / n;
	float du = (all->right - all->left) / n;
	s_frame.left = all->left + du * f;
	s_frame.right = s_frame.left + du;
	C2D_Image img = { s_img.tex, &s_frame };

	float angle = ui.load_wobble * (float)M_PI / 180.0f * sinf(2.0f * (float)M_PI * t / ui.load_wobble_secs);
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	float slider = osGet3DSliderState();
	hud_prepare_2d();
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	for (int eye = 0; eye < (slider > 0.0f ? 2 : 1); eye++) {
		C2D_SceneBegin(render_top_target(eye));
		C2D_DrawImageAtRotated(img, TOP_W / 2.0f, TOP_H / 2.0f, 0.5f, angle, &tint, ui.load_scale, ui.load_scale);
		C2D_Flush();
	}
}
