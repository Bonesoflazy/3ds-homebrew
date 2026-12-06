// Villagers (where they stand, their sprite, favorite crop, what they sell) and reputation tiers.
// Everything they SAY is in romfs/dialogue.txt, under [<key>.<situation>] sections.
#include <stddef.h>
#include "game.h"

// ------------------------------------------------------------------------------------------------
// Shops. Prices are in credits. (The rod's price comes from tuning.txt: rod_price.)
// ------------------------------------------------------------------------------------------------
static const ShopItem tobin_shop[] = {
	{ SHOP_UPGRADE, UPG_FIELD2, 300, TIER_NEUTRAL, "Lease the south field" },
};
static const ShopItem mira_shop[] = {
	{ SHOP_SEEDS, 0, 10, TIER_DISTRUSTED, "Starroot seed" },
	{ SHOP_SEEDS, 1, 20, TIER_NEUTRAL,    "Glowberry seed" },
	{ SHOP_SEEDS, 2, 40, TIER_FRIENDLY,   "Lava Pepper seed" },
};
static const ShopItem wren_shop[] = {
	{ SHOP_UPGRADE, UPG_BIG_CAN, 150, TIER_DISTRUSTED, "Big watering can" },
	{ SHOP_UPGRADE, UPG_ROD,       0, TIER_DISTRUSTED, "Heat-proof fishing rod" },
};

// ------------------------------------------------------------------------------------------------
// Villagers. Order matters: ELDER_INDEX / PIP_INDEX / WREN_INDEX in game.h, and saves store "met" by position.
// ------------------------------------------------------------------------------------------------
#define SHOP(s) s, (int)(sizeof(s) / sizeof(s[0]))
const NpcDef npc_defs[] = {
	//  name     key      sheet  tx  ty  facing    wanders  fav  shop               no_money
	{ "Tobin", "tobin",  2,    26,  8, DIR_DOWN, false,   0,   SHOP(tobin_shop) },
	{ "Mira",  "mira",   1,    41,  7, DIR_DOWN, false,   1,   SHOP(mira_shop)  },   // beside her garden, off the path
	{ "Pip",   "pip",    3,    33, 19, DIR_DOWN, true,    1,   NULL, 0, true    },   // a kid: no money to buy your goods
	{ "Wren",  "wren",   4,    50,  8, DIR_LEFT, false,   2,   SHOP(wren_shop)  },
};
const int npc_count = sizeof(npc_defs) / sizeof(npc_defs[0]);

// ------------------------------------------------------------------------------------------------
// Reputation tiers
// ------------------------------------------------------------------------------------------------
int rep_tier(int rep)
{
	if (rep < tuning.wary_at)     return TIER_DISTRUSTED;
	if (rep < tuning.neutral_at)  return TIER_WARY;
	if (rep < tuning.friendly_at) return TIER_NEUTRAL;
	if (rep < tuning.trusted_at)  return TIER_FRIENDLY;
	return TIER_TRUSTED;
}

const char* rep_tier_name(int tier)
{
	static const char* const names[] = { "Distrusted", "Wary", "Neutral", "Friendly", "Trusted" };
	return names[tier];
}

u32 rep_tier_color(int tier)
{
	switch (tier) {
	case TIER_DISTRUSTED: return C2D_Color32(240,  90,  80, 255);
	case TIER_WARY:       return C2D_Color32(240, 170,  80, 255);
	case TIER_NEUTRAL:    return C2D_Color32(220, 220, 220, 255);
	case TIER_FRIENDLY:   return C2D_Color32(130, 220, 120, 255);
	default:              return C2D_Color32(120, 220, 250, 255);
	}
}

float rep_price_mult(int tier)
{
	static const float mult[] = { 0.5f, 0.8f, 1.0f, 1.1f, 1.25f };
	return mult[tier];
}
