/*
 * sprawl_types.h — Core types & shared state for Sprawl Isle (Public Holiday Release)
 * Works identically on ESP32-P4 / S31 Launchers and Windows PC Launcher.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "e3d.h"

/* ── RGB565 Color Helpers ───────────────────────────────────────────────── */
static inline uint16_t sp_rgb565(int r, int g, int b) {
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

/* Fast exact 50% alpha blend of two RGB565 pixels (for 50%-transparent balloons!) */
static inline uint16_t sp_blend50(uint16_t dst, uint16_t src) {
    return (uint16_t)(((dst & 0xF7DEu) >> 1) + ((src & 0xF7DEu) >> 1));
}

/* ── Zones & Mission Enums ──────────────────────────────────────────────── */
typedef enum {
    CLASS_FIGHTER = 0,
    CLASS_ARCHMAGE,
    CLASS_PRIEST,
    CLASS_PALADIN,
    CLASS_GADGETEER,
    CLASS_RANGER,
    CLASS_BOXER,
    CLASS_WITCH,
    CLASS_COUNT,
} sp_class_t;

typedef enum {
    ZONE_ISLAND = 0,
    ZONE_INN,
    ZONE_MISSION,
} sp_zone_t;

typedef enum {
    MSTYLE_FOREST = 0,
    MSTYLE_CAVE   = 1,
    MSTYLE_CASTLE = 2,
    MSTYLE_COUNT  = 3,
} sp_mstyle_t;

typedef enum {
    MDIFF_EASY   = 0,
    MDIFF_NORMAL = 1,
    MDIFF_HARD   = 2,
    MDIFF_COUNT  = 3,
} sp_mdiff_t;

typedef enum {
    WEATHER_CLEAR = 0,
    WEATHER_BREEZY,
    WEATHER_DRIZZLE,
    WEATHER_FOGGY,
    WEATHER_COUNT,
} sp_weather_t;

/* ── UI Overlays / Modals ───────────────────────────────────────────────── */
typedef enum {
    UI_NONE = 0,
    UI_CHAT_KB,      /* On-screen QWERTY keyboard popup (for LAN chat or NPC chat) */
    UI_EMOTE,        /* Group Emote & tactical callout window */
    UI_KIOSK,        /* 3x3 Mission Kiosk picker */
    UI_SHOP,         /* Buy/Sell General Shop */
    UI_NPC_CHAT,     /* Sit-down NPC Chatbot dialog (with Offer Coffee!) */
    UI_INN_BED,      /* Harbor Inn rest/sleep modal */
    UI_LAN_LOBBY,    /* 4-player Local LAN Host/Join lobby */
    UI_PAUSE,        /* Main Nested Game Menu */
    UI_SET_DISPLAY,  /* Nested Page: Combined Display & Audio Settings */
    UI_SET_CONTROLS, /* Nested Page: Visual Xbox Controller Guide + Preset & Remapper */
    UI_SET_HERO,     /* Nested Page: Hero Profile, Class, Stance & Bag */
    UI_CUSTOM_MAPS,  /* Load Custom .spmap Selector */
    UI_PARTY,        /* AI Party Followers & Stance Manager */
    UI_FORGE,        /* Blacksmith Forge & Works (+1 Upgrades for 5 Equipment Pieces!) */
    UI_GOALS,        /* Main Storyline, Radial Quests, Gotta Read Them All & Compass Goal Selector! */
    UI_GUILD_DESK,   /* Guild Office Bunny Girl Receptionist: Recruit Followers (Archer/Fighter/Mage) & Tickets! */
} sp_ui_mode_t;

/* ── Remappable Controller Actions (Skyrim Xbox / Classic / Custom!) ────── */
typedef enum {
    ACT_ACTION = 0,   /* Unified Attack / Interact (Skyrim: A + RT) */
    ACT_JUMP,         /* Jump (Skyrim & Classic: B) */
    ACT_SPRINT,       /* Hold to Sprint / Run (Skyrim: LB) */
    ACT_SNEAK,        /* Sneak / Crouch Toggle (Skyrim: L3) */
    ACT_WEAPON,       /* Draw / Sheathe Weapon (Skyrim: X) */
    ACT_POV,          /* 1st / 3rd Person View Toggle (Skyrim: R3) */
    ACT_TORCH,        /* Off-Hand Handheld Torch (Skyrim: LT) */
    ACT_ANTIDOTE,     /* Antidote / Class Skill (Skyrim: RB) */
    ACT_CHAT,         /* Dedicated Party Chat / OSK (Skyrim: VIEW/SELECT) */
    ACT_VOICE_AUDIO,  /* Toggle Voice / Audio Mute (Skyrim: D-PAD UP) */
    ACT_QUICK_HEAL,   /* Quick Potion / Berry Use (Skyrim: D-PAD LEFT) */
    ACT_MENU,         /* Start Menu — Gateway to ALL Menus (Skyrim: START) */
    ACT_COUNT
} sp_ctrl_act_t;

/* ── Loot & Inventory ───────────────────────────────────────────────────── */
enum {
    LOOT_SLIME_GEL = 0,   /* Low-tier (Wild island edge) */
    LOOT_MOSS_CLUMP,      /* Low-tier */
    LOOT_BONE_SHARD,      /* Low-tier */
    LOOT_WILD_FANG,       /* Low-tier */
    LOOT_WILD_BERRIES,    /* Forageable from Berry Bushes! Eat (+25 HP) or Sell (8G)! */
    LOOT_FOREST_CORE,     /* High-tier (Mission) */
    LOOT_CAVE_CRYSTAL,    /* High-tier */
    LOOT_DARK_CREST,      /* High-tier */
    LOOT_MIMIC_RUBY,      /* High-tier */
    LOOT_LANCER_EMBLEM,   /* High-tier (Hard Boss) */
    LOOT_ANTIDOTE_HERB,   /* Forageable Seafoa medicinal herb (cures Poison & Herbalist quest!) */
    LOOT_COUNT,
};

typedef struct {
    const char *name;
    int         sell_price;
    bool        high_tier;
} sp_loot_def_t;

extern const sp_loot_def_t g_loot_defs[LOOT_COUNT];

/* ── World Grid Limits (Supports up to FULL 1:1 864x672 [1,728m x 1,344m] Twin-World Streaming!) ── */
#define SP_MAX_MAP_W  896
#define SP_MAX_MAP_H  688
#define SP_MAX_CHUNKS 300
#define SP_ISLE_W     96
#define SP_ISLE_H     60
#define SP_TILE_SIZE  2.0f

#define SP_MISS_W     48
#define SP_MISS_H     48

#define SP_INN_W      16
#define SP_INN_H      12

enum {
    TILE_OCEAN = 0,
    TILE_SAND,
    TILE_GRASS,
    TILE_WILD_GRASS,
    TILE_PATH,
    TILE_FARM,
    TILE_WOOD_FLOOR,
    TILE_FOREST_FLOOR,
    TILE_CAVE_FLOOR,
    TILE_CASTLE_FLOOR,
    TILE_WALL_STONE,
    TILE_WALL_WOOD,
    TILE_WALL_FOREST,
    TILE_WALL_CAVE,
    TILE_WALL_CASTLE,
    TILE_FENCE,
    TILE_SPARSE_PATH,   /* New Path Item: Sparse dirt trail & stepping stones through wild grass! */
};

/* ── Static Props & Landmarks ───────────────────────────────────────────── */
typedef enum {
    PROP_TREE = 0,
    PROP_PINE,
    PROP_BUSH,
    PROP_ROCK,
    PROP_STALAGMITE,
    PROP_CRYSTAL,
    PROP_PILLAR,
    PROP_LANTERN,
    PROP_COFFEE_SHOP,
    PROP_GEN_SHOP,
    PROP_INN_EXT,
    PROP_BARN,
    PROP_SHED,
    PROP_KIOSK,
    PROP_COTTAGE,
    PROP_COFFEE_TABLE,
    PROP_CROP_PLOT,
    PROP_DUMMY,
    PROP_OBSTACLE_BOX,
    PROP_BED,
    PROP_PORTAL,
    PROP_ARCH,
    PROP_TOWNHOME,      /* Tall 2-story residential house */
    PROP_GUILD_HALL,    /* Grand wide municipal / guild hall */
    PROP_PALM,          /* Coastal island palm tree */
    PROP_ITEM_COFFEE,   /* Placed world pickup: Hot Coffee */
    PROP_ITEM_POTION,   /* Placed world pickup: Health Potion */
    PROP_ITEM_CHEST,    /* Placed world pickup: Gold Treasure Chest */
    PROP_CAMPFIRE,      /* Glowing stone campfire brazier (emits warm night halo!) */
    PROP_CRYSTAL_LAMP,  /* Glowing crystal orb pedestal (emits cool night halo!) */
    PROP_CHERRY_TREE,   /* Pink cherry blossom tree */
    PROP_WILLOW_TREE,   /* Drooping weeping willow tree */
    PROP_ANIMAL_CAT,    /* Village tabby cat */
    PROP_ANIMAL_DOG,    /* Farm dog */
    PROP_ANIMAL_SHEEP,  /* Fluffy grazing sheep */
    PROP_ANIMAL_CHICKEN,/* Island pecking chicken */
    PROP_ANIMAL_DEER,   /* Forest antlered deer */
    PROP_PLAQUE,        /* Small brass square plaque mounted on landmarks (flavor text!) */
    PROP_MSG_POST,      /* Village Crossroads Daily Fact / Saying Message Post */
    PROP_CAVE_ENTRANCE, /* Integrated rocky cave arch with timber frame, closed back & torch */
    PROP_HERB,          /* Small Seafoa Antidote Herb plant (cures Poison + Herbalist fetch quest!) */
    PROP_TORCH,         /* Standing dungeon/village iron torch with animated flame & rising smoke */
    PROP_CANDLE,        /* Cozy brass 3-candle cluster with gentle flickering flames */
    PROP_ITEM_TORCH,    /* Placed world pickup: Handheld Torch item (+1 Torch, press [F] to light!) */
    PROP_CHAIR,         /* 4-legged wooden chair with slatted backrest */
    PROP_FIREPLACE,     /* Carved stone fireplace & chimney with animated fire, smoke & warm halo */
    PROP_DINING_TABLE,  /* 4-legged dining table set with ceramic plates, cups & meal */
    PROP_SHELF,         /* Stocked wooden bookshelf / cupboard with books & pottery */
    PROP_DOUBLE_BED,    /* Cozy double bed with twin pillows for married couples' homes */
    PROP_SPIDER_WEB,    /* Transparent cuttable spider silk web spanning cave corridor! */
    PROP_FORGE,         /* Blacksmith Forge & Works building (starter barrels + +1 smith!) */
    PROP_BARREL_WEAP,   /* Starter Weapons Barrel (0G value, free for adventurers!) */
    PROP_BARREL_ARMOR,  /* Starter Wearables Barrel (0G value, free for adventurers!) */
    PROP_ANVIL,         /* Blacksmith Anvil & Quench Tub (opens Torg's Forge UI!) */
    PROP_HOUSE_COASTAL, /* Island Village House Style 2: Whitewashed Coastal Villa w/ Porch & Blue Roof */
    PROP_HOUSE_CHALET,  /* Island Village House Style 3: Stone-Base Cedar Chalet w/ Terracotta Roof */
    PROP_TENT,          /* Pitched A-frame canvas camp tent (outdoor NPC sleep & player camping!) */
    PROP_THRONE,        /* Gothic Vampire Throne on crimson-carpeted stone dais (Castle F1!) */
    PROP_COFFIN,        /* Ornate dark ebony & crimson-lined Vampire Coffin (Castle F2 bedroom!) */
    PROP_CAGE,          /* Iron-barred dungeon Wolf Cage (Castle Basement!) */
    PROP_TORTURE_RACK,  /* Dungeon wooden stocks / torture rack & chains (Castle Basement!) */
    PROP_STAIRS,        /* Carved stone stairwell marker (Castle F1 <-> F2 <-> Basement!) */
    PROP_WOLF,          /* Snarling grey dungeon wolf inside Basement Wolf Cages! */
    PROP_FERRY_BOAT,    /* Coastal wooden Ferry Sailboat w/ billowing sail, bow lantern & Ferryman! */
    PROP_DOCK,          /* Timber Ferry Pier / Dock extending into the harbor with pier lantern! */
    PROP_CASTLE_WALL,   /* Solid 6m stone curtain ring wall topped with crenellated battlements! */
    PROP_CASTLE_TOWER,  /* Massive square corner castle tower with 4-sided battlements & banner! */
    PROP_CASTLE_KEEP,   /* Towering Gothic central castle keep with twin spires & crimson windows! */
    PROP_CASTLE_GATE,   /* Fortified twin-turret castle gatehouse with battlements & open archway! */
    PROP_STEAMPUNK_ENTRY,/* Surface Steampunk Underground Rail Station entrance w/ brass gears & steam! */
    PROP_TICKET_BOOTH,  /* Brass-and-mahogany underground rail ticket booth w/ warm globe lamp! */
    PROP_BENCH,         /* Wrought-iron & oak station waiting bench (sit-able!) */
    PROP_RAIL_TRACK,    /* 6m timber-tie & twin-iron rail trackbed segment! */
    PROP_SP_CLOCK_TOWER,/* Iconic Steampunk Brass & Copper Central Clock Tower! */
    PROP_SP_GEAR_MONUMENT,/* Giant interlocking brass cogwheel plaza monument w/ steam! */
    PROP_SP_STEAM_PIPE, /* Overhead riveted brass street steam-pipe arch & pressure gauge! */
    PROP_SP_BOILER_TANK,/* Pressurized brass & copper city steam boiler / water tower! */
    PROP_ONSEN_POOL,    /* Steaming outdoor Japanese Rotenburo hot spring rock basin (pay 15G to soak!) */
    PROP_ONSEN_TORII,   /* Traditional vermilion & cedar Japanese Torii entrance gate! */
    PROP_HORSE,         /* 3D Medieval Horse (variant 0=Chestnut Bay, 1=White Destrier, 2=Black Charger!) */
    PROP_MED_BANNER,    /* Tall Crimson & Gold Feudal Heraldic Banner & Weapon Stand */
    PROP_MED_WELL,      /* Medieval Carved Stone Village Well w/ Roof & Bucket */
    PROP_TREE_APT,      /* Massive Castle-Keep-sized 4-Story Living Great-Tree Apartment Building! */
    PROP_OBELISK,       /* Carved Golden Sandstone Egyptian Obelisk w/ Turquoise Inlays */
    PROP_PYRAMID,       /* Stepped Sandstone Egyptian Mini-Pyramid Shrine w/ Gold Apex */
    PROP_LAUNCHPAD,     /* Gnomish Gunpowder Launchpad Gantry, Blast Pad & Powder Kegs! */
    PROP_ROCKET,        /* Sketchy Patchwork Metal Gunpowder Rocket (Blasts into the Aether!) */
    PROP_AIRLOCK,       /* Questionable Gnomish Space Station Airlock / Return Escape Pod! */
    PROP_BRIDGE,        /* 6m 3D Timber & Stone River Bridge Segment w/ Railings, Pilings & Lanterns! */
    PROP_ANIMAL_BIRD,   /* Flying/Circling Wild Bird (0=Sky Hawk, 1=Woodland Songbird, 2=Desert Falcon!) */
    PROP_ANIMAL_BAT,    /* Giant Swooping Gothic Bat (Vampire Island!) */
    PROP_TOMBSTONE,     /* Carved Graveyard Tombstone (variant 0 = Monique - Loved Child; 1..15 = funny epitaphs!) */
    PROP_ANIMAL_CRAB,   /* Scuttling Coastal Beach Crab (Seafoa & AI Island shores!) */
    PROP_ANIMAL_SEAGULL,/* Circling Coastal Seagull overhead (Seafoa & AI Island!) */
    PROP_GUILD_DESK,    /* Long L-shaped Wooden Guild Reception Desk w/ Brass Bell, Ledgers & Quills */
    PROP_QUEST_BOARD,   /* Wall-mounted Guild Quest & Bounty Board w/ Pinned Parchments & Map */
    PROP_WEAPON_RACK,   /* Guild Hall Wall Weapon Rack displaying Swords, Spears & Battle-Axe */
    PROP_RUG,           /* Warm Woven Geometric Tavern / Guild Hall Floor Rug (non-solid) */
    PROP_GIANT_CARROT,  /* Colossal Volcanic-Soil Giant Carrot (Carrotvale Bunny-Girl Village!) */
    PROP_STANDING_STONE,/* Skyrim-style Carved Rune Standing Stone Monolith Circle! */
    PROP_AMBUSH_CART,   /* Baldur's Gate-style Overturned Roadside Ambush Merchant Wagon! */
    PROP_LEAF_PUZZLE,   /* Harry Potter-style Swirling Floating Golden-Leaf Rune Puzzle Ring! */
    PROP_HACK_NODE,     /* Cyberpunk-Steampunk Clockwork Brass Data-Relay Hack Terminal! */
    PROP_WASP_HIVE,     /* Papery Giant Wasp Hive Mound (spawns Giant Wasp swarms!) */
    PROP_LAMIA_NEST,    /* Mossy Serpentine Underground Lamia Nest Vault Entrance! */
    PROP_CW_WALL_ARC,   /* Curved Steampunk Brass-Trimmed City Wall Arc (3 arcs + 3 gates = whole 144m city!) */
} sp_prop_kind_t;

#define SP_PLAQUE_COUNT 48
#define SP_SECRET_PLAQUE_FIRST 40

#define SP_MAX_PROPS   5200
#define SP_MAX_PORTALS 12

typedef struct {
    char  label[24];      /* e.g. "Perspone Portal -> East" */
    char  target_map[32]; /* "" = same-map fast travel, "DEFAULT" = base island, or "*.spmap" */
    float x, z;
    float dst_x, dst_z;   /* 0,0 = target map default spawn */
} sp_portal_t;

typedef struct {
    sp_prop_kind_t kind;
    float x, y, z;
    float yaw;
    float radius;       /* collision radius (0 = non-solid) */
    uint8_t variant;
    bool solid;
    int  hit_flash;     /* for practice dummies! */
} sp_prop_t;

/* ── Island Community Chatbot NPCs (Up to 24 incl. Married Couples!) ────── */
#define SP_NPC_COUNT     6
#define SP_MAX_NPCS      48
#define SP_MAX_DLG_NODES 6

typedef struct __attribute__((packed)) {
    char    npc_text[76];
    char    choice_label[3][22];
    int8_t  choice_next[3];     /* 0..5 next node, -1 = close */
    uint8_t choice_action[3];   /* 0=None, 1=Shop, 2=OfferCoffee, 3=Mission, 4=Heal, 5=RestSave */
    uint8_t pad[6];
} sp_dlg_node_t;

typedef struct {
    int   id;
    char  name_buf[20];
    char  role_buf[28];
    const char *name;
    const char *role;
    uint8_t role_id;
    uint8_t model_id;           /* 0..5 Hero Class models, 6..11 Villager models */
    uint8_t personality;
    float home_x, home_z;
    float x, y, z, yaw;
    uint32_t shirt_rgb;
    uint32_t hat_rgb;
    uint8_t  zone;              /* ZONE_ISLAND or ZONE_INN */
    bool  sitting;
    float sit_timer;
    char  balloon[72];
    float balloon_timer;
    float chatter_cd;
    int   coffee_given;
    /* Living Day/Night Walking Schedule (NEVER teleports!) & Outdoor Tent State */
    float door_x, door_z;       /* Nearest house/stairs doorway target for walking to sleep */
    bool  has_home_door;        /* false -> pitches a 3D outdoor camp tent at night! */
    uint8_t sched_state;        /* 0=AWAKE, 1=WALK_HOME, 2=SLEEP_INDOORS, 3=SLEEP_TENT, 4=WALK_OUT, 5=HOSTILE/GONE */
    bool  is_nocturnal;         /* true for Zombies (model 13) & Vampire (model 12): awake at night! */
    bool  is_prisoner;          /* true for Basement prisoner "Food" (stays inside cell 24/7) */
    float walk_phase;
    /* Optional custom branching conversation tree from .spmap */
    bool  has_custom_dlg;
    uint8_t num_dlg_nodes;
    sp_dlg_node_t dlg_nodes[SP_MAX_DLG_NODES];
} sp_npc_t;

/* ── Enemies & Combat ───────────────────────────────────────────────────── */
typedef enum {
    EN_SLIME_GREEN = 0,
    EN_SLIME_BLUE,
    EN_SKEL_SWORD,
    EN_SKEL_ARCHER,
    EN_SKEL_MAGE,
    EN_SKEL_BIG,        /* Bone-Quake 360 shockwave */
    EN_MIMIC,           /* Disguised chest -> springs open! */
    EN_DK_SWORD,        /* Dark Knight Swordsman */
    EN_DK_XBOW,         /* Dark Knight Crossbowman (3D arrows) */
    EN_DK_CAPTAIN,      /* Mini-boss */
    EN_DREAD_LANCER,    /* Hard Boss: Horizontal Joust-Pike Rushing Crush Charge! */
    EN_SPIDER,          /* Lab Spider: Ranged venom spit + arm swipe! */
    EN_SPIDER_MB,       /* Giant Brood Spider Mini-Boss: Ranged venom spit + heavy arm swipe! */
    EN_SPIDER_BOSS,     /* Labrynth Spider Queen Boss: Ranged spit + arm swipe + Poison Bite! */
    EN_MERMAN,          /* Water-pond Merman Warrior (Coral Trident / Sea Axe melee!) */
    EN_MERWOMAN,        /* Water-pond Merwoman Archer (Coral Bow / Crossbow ranged!) */
    EN_MERFOLK_MB,      /* Merfolk Warlord Mini-Boss (Armored Trident/Mace + Water Bolt!) */
    EN_MERFOLK_BOSS,    /* Abyssal Merfolk Tide Lord Boss (Coral Volley + Tidal Surge!) */
    EN_VAMPIRE,         /* Provoked Vampire Lord (Count Vaelor — fast strike + crimson bolt!) */
    EN_ZOMBIE,          /* Provoked Zombie Villager (shambling melee swipe if attacked!) */
    EN_WEREWOLF,        /* Shaggy Swamp Werewolf beast (fast lunging melee claws; 1.85x Alpha Map Boss!) */
    EN_GOBLIN,          /* Hunched Mossy Swamp Goblin raider w/ jagged blade */
    EN_FERAL_ZOMBIE,    /* Rotting Bog Feral Ghoul/Zombie (distinct hunched bone-rib look vs village zombies!) */
    EN_BIG_BAD,         /* Malakor, The Hollow Sovereign — Main Storyline Final Big Bad! */
    EN_GIANT_WASP,      /* Oversized Hovering Yellow-Black Striped Giant Wasp w/ Barbed Stinger! */
    EN_WOOD_DRYAD,      /* Tall Bark-and-Emerald Wood Dryad Forest Spirit w/ Antler Crown! */
    EN_HORNED_BUNNY,    /* Fluffy Isekai Almiraj Horned Bunny (Carrotvale Giant Carrot Thief!) */
    EN_WOLF_KOBOLD,     /* Canine Wolf-Headed Armored Kobold Raider w/ Buckler & Polearm! */
    EN_LAMIA_WILD,      /* Underground Serpentine Lamia Guardian (Swamps, Lowlands & Lagoons!) */
} sp_enemy_kind_t;

#define SP_MAX_ENEMIES 96

typedef struct {
    bool active;
    sp_enemy_kind_t kind;
    bool is_boss;
    bool is_wild;       /* Island wild edge respawner */
    float home_x, home_z;
    float x, y, z, yaw;
    float prev_x, prev_z, walk_phase; /* For 8-leg spider walking animation & gait! */
    int hp, max_hp;
    int atk;
    float speed;
    float atk_cd;
    float hit_flash;
    float respawn_t;
    /* Boss / special states */
    uint8_t state;      /* 0=idle/chase, 1=telegraph charge, 2=charging, 3=staggered, 4=mimic_closed */
    float state_t;
    float charge_vx, charge_vz;
} sp_enemy_t;

/* ── Projectiles (3D Arrows, Magic Bolts, Bone-Quake Ring) ──────────────── */
#define SP_MAX_PROJ 24

typedef struct {
    bool active;
    uint8_t kind;       /* 0=arrow, 1=magic_bolt, 2=player_bolt, 3=shockwave_ring, 4=venom_spit, 5=melee_fx */
    uint8_t style;      /* Hero class 0..6 for bespoke class magic/slash sprite! */
    bool from_player;
    float x, y, z;
    float vx, vy, vz;
    float yaw, pitch;
    float life;
    float radius;
    int dmg;
} sp_proj_t;

/* ── Skyrim-Style Center Reticle Look Target ────────────────────────────── */
typedef enum {
    RET_NONE = 0,
    RET_NPC,
    RET_DROP,
    RET_DEATH_PACK,
    RET_TENT,
    RET_PORTAL,
    RET_PROP,
    RET_INN_EXIT,
    RET_TRAIN,
    RET_ISLAND_KIOSK,
} sp_reticle_kind_t;

/* ── Emote Definitions ──────────────────────────────────────────────────── */
#define SP_EMOTE_COUNT 12

typedef struct {
    const char *label;
    const char *balloon_text;
    const char *tag;
} sp_emote_def_t;

extern const sp_emote_def_t g_emotes[SP_EMOTE_COUNT];

/* ── 8-Player Local LAN Cross-Play & AI Followers State ─────────────────── */
#define SP_MAX_PARTY      8
#define SP_MAX_FOLLOWERS  3
#define SP_LAN_PORT       41942
#define SP_MAX_DISCOVERED 6

typedef enum {
    F_STANCE_FOLLOW = 0,
    F_STANCE_ATTACK = 1,
    F_STANCE_HOLD   = 2,
} sp_fstance_t;

typedef struct {
    bool       active;
    char       name[16];
    sp_class_t hero_class;
    int        npc_id;        /* >= 0 if recruited from an island NPC, -1 if summoned adventurer */
    float      x, y, z, yaw;
    float      prev_x, prev_z, walk_phase;
    int        hp, max_hp;
    float      atk_cd;
    float      atk_anim;
    uint8_t    atk_combo;
    float      heal_cd;
    float      hit_flash;
    float      ko_timer;
    char       balloon[64];
    float      balloon_timer;
} sp_follower_t;

typedef enum {
    LAN_OFF = 0,
    LAN_HOST,
    LAN_CLIENT,
} sp_lan_role_t;

typedef struct {
    bool  active;
    bool  is_bot;        /* true when synced from Host's AI Follower */
    uint8_t slot;
    char  name[16];
    float x, y, z, yaw;
    float prev_x, prev_z, walk_phase;
    float tx, ty, tz, tyaw; /* smooth interpolation targets */
    bool  has_pos;
    uint16_t hp, max_hp;
    uint8_t zone;
    uint8_t mstyle;
    uint8_t mdiff;
    uint8_t weapon_tier;
    uint8_t hero_class;
    uint8_t atk_anim;
    char  balloon[64];
    float balloon_timer;
    float last_seen_t;
    /* Host-only peer endpoint & unique client ID (prevents slot contention!) */
    uint8_t  ip[4];
    uint16_t port;
    uint32_t client_uid;
} sp_peer_t;

typedef struct {
    bool valid;
    char host_name[16];
    uint8_t ip[4];
    uint16_t port;
    uint8_t players;
    uint8_t zone;
    float last_seen_t;
} sp_lan_host_info_t;

/* ── Physical Loot Pouches & Dark Souls Death Corpse Pack ───────────────── */
#define SP_MAX_DROPS 32

typedef struct {
    bool    active;
    bool    is_death_pack;    /* true = Persistent Dark Souls corpse bundle! */
    float   x, y, z;
    int     gold;
    int     coffee, potions, torches;
    int     loot[LOOT_COUNT];
    int     equip_weap_pieces;
    int     equip_armor_pieces;
    int     weapon_tier;
    int     armor_tier;
    int     weapon_plus;
    int     armor_plus;
    uint8_t zone;
    char    map_file[48];
} sp_drop_t;

/* ── Floating Damage / Pickup Popups ────────────────────────────────────── */
#define SP_MAX_FLOATS 16

typedef struct {
    bool active;
    float x, y, z;
    float life;
    char text[28];
    uint16_t color;
} sp_float_t;

/* ── Master Game State ──────────────────────────────────────────────────── */
typedef struct {
    int fb_w, fb_h;
    uint16_t *fb;
    e3d_t *e3d;

    /* Player */
    char  player_name[16];
    float px, py, pz;
    float pyaw;
    float cam_yaw;
    float cam_pitch;        /* Up/Down vertical look pitch (Right Stick Y!) */
    float cam_dist;
    float jump_y;           /* Jump height offset above terrain */
    float jump_vy;          /* Vertical jump velocity */
    bool  on_ground;        /* True when grounded (allows B Jump!) */
    int   hp, max_hp;
    int   level;
    int   xp;
    int   xp_next;
    int   monsters_slain;
    int   gold;
    int   coffee;
    int   potions;
    int   torches;          /* Handheld Torch item count (press [F] or MENU to light!) */
    bool  torch_lit;        /* True while hero is holding a lit flickering torch */
    float torch_fuel_t;     /* Remaining burn seconds on current lit torch (90s each) */
    int   weapon_tier;      /* 0..3 */
    int   armor_tier;       /* 0..3 */
    int   weapon_plus;      /* Blacksmith +1/+2/+3... upgrade level (5 pieces per +1!) */
    int   armor_plus;       /* Blacksmith +1/+2/+3... wearable upgrade level */
    int   equip_weap_pieces;/* Salvaged weapon pieces for Smith +1 upgrades (non-starter!) */
    int   equip_armor_pieces;/* Salvaged wearable pieces for Smith +1 upgrades (non-starter!) */
    bool  has_starter_weap; /* 0-value starter weapon taken from Forge barrel */
    bool  has_starter_armor;/* 0-value starter wearable taken from Forge barrel */
    bool  has_katana;       /* Traditional curved Japanese Katana acquired at Yukimi Onsen! */
    bool  equip_katana;     /* True when wielding Katana instead of default class weapon */
    sp_class_t hero_class;  /* 0..6: Fighter, Archmage, Priest, Paladin, Gadgeteer, Ranger, Boxer */
    int   loot[LOOT_COUNT];
    int   missions_cleared[MSTYLE_COUNT][MDIFF_COUNT];
    float atk_anim;
    float atk_cd;
    uint8_t atk_combo;      /* Alternates 0/1 for left-right boxing punches & combo swings! */
    float walk_phase;       /* Smooth walking leg/arm stride phase */
    bool  is_moving;        /* True while moving this frame */
    bool  weapon_armed;     /* true = weapon drawn out in front; false = unarmed arms down ([U]/X toggle) */
    bool  sneaking;         /* true = crouched stealth mode ([Z]/L3 toggle -> shadow hiding + 2.5x Sneak Atk!) */
    bool  sprinting;        /* true while holding Sprint/Run (LB / Shift) */
    float stamina;          /* 0..100 Sprint & exertion stamina (refilled & boosted by Well Rested!) */
    float max_stamina;
    float well_rested_t;    /* Remaining seconds of Well Rested buff (granted after ~2m outdoor tent rest!) */
    bool  tent_pitched;     /* Player's pitched outdoor camp tent */
    float tent_x, tent_y, tent_z;
    bool  in_tent;          /* Currently resting inside pitched outdoor tent (does NOT skip time!) */
    float tent_rest_t;      /* Real-time seconds spent resting in tent (120s -> Well Rested!) */
    bool  lights_out;       /* True late at night when villagers are asleep indoors (village lamps off!) */
    int   stealth_vis;      /* 0..100 current light/shadow visibility exposure */
    uint8_t stealth_state;  /* 0=HIDDEN, 1=CAUTION, 2=DETECTED */
    float invuln_t;
    float poison_t;         /* Remaining Poison status duration (seconds) */
    float poison_tick_t;    /* Countdown to next Poison damage tick */
    float antidote_cd;      /* Cooldown on learned Antidote skill */
    bool  has_antidote_skill; /* Learned from Seafoa Herbalist fetch quest! */
    uint8_t herb_quest_state; /* 0=not started, 1=active (gather 3 herbs), 2=complete */
    float sit_timer;
    int   sit_npc_id;       /* -1 if standing */

    /* Player own speech balloon */
    char  my_balloon[64];
    float my_balloon_t;

    /* Active Zone & Mission */
    sp_zone_t   zone;
    char        interior_title[40];   /* Name of currently entered house/shop/inn/barn interior */
    sp_prop_kind_t interior_kind;     /* Building type entered (determines interior interactions!) */
    sp_mstyle_t mission_style;
    sp_mdiff_t  mission_diff;
    uint32_t    mission_seed;
    bool        mission_cleared;
    int         mission_enemies_left;
    float       return_x, return_z;

    /* World Tile Grid & Height (heap-allocated in PSRAM up to 896x688; sliding-window streamed when >300 chunks!) */
    int      map_w, map_h;
    uint8_t *tiles;
    float   *heights;
    e3d_mesh *terrain_chunks[SP_MAX_CHUNKS];
    e3d_mesh *mid_chunks[SP_MAX_CHUNKS];   /* Preloaded/streamed 2x2 textured Mid-LOD chunks! */
    e3d_mesh *lod_chunks[SP_MAX_CHUNKS];   /* Preloaded/streamed 4x4 untextured Far-LOD color-bleed chunks! */
    float    chunk_cx[SP_MAX_CHUNKS], chunk_cz[SP_MAX_CHUNKS];
    int16_t  chunk_gx[SP_MAX_CHUNKS], chunk_gz[SP_MAX_CHUNKS];
    int      nchunks;
    bool     stream_terrain;
    int      stream_pcx, stream_pcz;
    e3d_mesh *ocean_mesh;

    /* Custom Map & Linked Seamless Regions (.spmap) */
    bool    is_custom_map;
    bool    is_underground;     /* True for underground .spmap dungeons (Merfolk Grotto / Spider Lab) -> 24/7 moody lighting! */
    bool    is_space_station;   /* True inside Gnomish Space Station -> pitch-black starfield sky, 3D Discworld & Orbiting Moon! */
    /* Gnomish Gunpowder Rocket Launchpad & Aether Flight State Machine */
    bool    has_rocket_ticket;  /* Bought 25G Launch Ticket from Bimble Blastwick */
    bool    has_rocket_pad;     /* Current map has a live Gnomish Launchpad & Sketchy Metal Rocket */
    uint8_t rocket_state;       /* 0=READY, 1=COUNTDOWN, 2=BLASTOFF, 3=REASSEMBLING */
    float   rocket_timer;
    float   rocket_x, rocket_y, rocket_z;
    float   rocket_alt;         /* Current vertical altitude offset during Aether blastoff! */
    uint8_t rocket_cam_mode;    /* 0=normal player cam, 1=fixed launchpad cam watching sketchy rocket blast skyward! */
    float   rocket_cam_x, rocket_cam_y, rocket_cam_z;
    uint8_t map_theme;          /* 0=Sprawl Tudor, 1=Threeshells Port, 2=Clockwork, 3=Elfwood, 4=Frosthold, 5=Sunstone */
    char    custom_map_file[48];
    char    custom_map_name[32];
    char    link_n[32], link_s[32], link_e[32], link_w[32];
    uint8_t edge_lock_mask;
    float   region_cd;
    char    map_list[12][48];
    int     nmap_list;

    /* Props, Portals, NPCs, Enemies, Projectiles, Popups */
    sp_prop_t   props[SP_MAX_PROPS];
    int         nprops;
    sp_portal_t portals[SP_MAX_PORTALS];
    int         nportals;
    /* Live Dock-to-Dock Ferry Boat Sailing State */
    bool  sailing;
    bool  sail_cross_map;
    bool  sail_swapped;
    float sail_t, sail_dur;
    float sail_x0, sail_z0, sail_x1, sail_z1;
    float sail_bx, sail_bz, sail_yaw;
    float sail_dst_x, sail_dst_z;
    char  sail_target_map[32];
    char  sail_label[32];

    /* Steampunk Underground 2-Car Steam Train & Fixed-Camera Cinematic State */
    bool    has_train;          /* True inside steam_station_south.spmap & steam_station_dest.spmap */
    uint8_t train_state;        /* 0=AWAY, 1=ARRIVING, 2=BOARDING, 3=DEPART_PLAYER, 4=DISEMBARK_WAIT, 5=DEPART_EMPTY */
    float   train_x;            /* Lead car (Car 1) world X along track (14..114; stop=64.0) */
    float   train_z;            /* Track centerline world Z (26.0) */
    float   train_speed;        /* Current speed (m/s) for wheel & steam puff timing */
    float   train_timer;        /* Countdown seconds for AWAY / BOARDING / DISEMBARK_WAIT */
    bool    player_on_train;    /* True while player avatar is seated in open-top Car 2 */
    uint8_t train_ride_cam;     /* 0=normal player cam, 1=fixed boarding cam watching depart, 2=fixed arrival cam watching pull-in */
    float   train_cam_x, train_cam_y, train_cam_z;
    bool    train_fading_out;
    bool    train_fading_in;
    float   fade_alpha;         /* 0.0 (clear) .. 1.0 (solid black transition) */
    uint8_t train_pass_mask;    /* Bitmask of platform NPCs currently aboard the open-top carts! */
    char    train_dest_map[32]; /* Opposite station .spmap filename */
    char    train_dest_name[32];/* Human-readable destination station name */
    sp_npc_t   npcs[SP_MAX_NPCS];
    int        nnpcs;
    int        dlg_node;        /* active custom dialogue branch node (0..5) */
    sp_enemy_t enemies[SP_MAX_ENEMIES];
    sp_proj_t  projs[SP_MAX_PROJ];
    sp_float_t floats[SP_MAX_FLOATS];
    sp_drop_t  drops[SP_MAX_DROPS]; /* Ground loot pouches (stay until area re-entered!) */
    sp_drop_t  death_pack;          /* Dark Souls death corpse drop (persists until retrieved!) */

    /* Time of Day & Weather */
    float        time_of_day;   /* 0.0 .. 24.0 */
    int          day_count;
    sp_weather_t weather;
    float        weather_timer;
    float        sim_time;
    uint32_t     anim_frame;    /* Frame counter for lightweight 4-frame fire/torch/candle animation */
    float        fps;

    /* Display, Brightness & Audio Preferences (controlled cleanly inside MENU [M]) */
    int          render_scale;  /* 40, 50, 67, 78, 88, 100 */
    int          active_rscale; /* Currently applied render scale (supports Dynamic Motion Scale!) */
    bool         dyn_scale;     /* Adaptive Dynamic Render Scale: drops to 50% while turning/running! */
    float        motion_hold_t; /* Smooth hold timer before snapping back to full render_scale */
    int          aa_mode;       /* 0 = Off, 1 = Edge AA */
    uint8_t      draw_dist;     /* 0 = Near, 1 = Mid, 2 = Full */
    uint8_t      fog_mode;      /* 0 = OFF, 1 = Near, 2 = Mid, 3 = Full */
    bool         far_lod;       /* true = Skyrim-style Far-LOD color bleed into fog */
    bool         show_fps;      /* toggleable in MENU [M] */
    bool         show_party_hud;/* toggleable in Settings (default OFF for clean HUD!) */
    bool         show_touch_hud;/* toggleable in Settings (default OFF for clean HUD / gamepad cruise!) */
    uint8_t      target_fps;    /* 0 = Off (Uncapped), 20, 30, 60 FPS Limiter! */
    bool         perf_surf;     /* Hardware PPA Performance Surface (768x450 / 768x432 / 640x384 -> PPA FIT!) */
    bool         surf_recreate_req; /* Signals main loop to live-recreate surface + e3d! */
    bool         first_person;  /* First-Person dungeon/exploration camera (MENU [M] or [V] -> FPS boost!) */
    uint8_t      brightness_lvl;/* 0=60%, 1=80%, 2=100%, 3=120%, 4=145% */
    int          audio_vol;     /* 0, 25, 50, 75, 100 */
    uint8_t      audio_mode;    /* 0=BGM+SFX, 1=SFX Only, 2=Music Only, 3=Mute */
    uint8_t      prev_audio_mode;/* Remembered mode when toggling Voice/Audio Mute! */
    float        zone_banner_t; /* Top location title fades out after 30s */

    /* Skyrim-Style Center Target Reticle & 3D Aim Convergence */
    sp_reticle_kind_t reticle_kind;
    int               reticle_idx;
    char              reticle_verb[16];
    char              reticle_name[40];
    bool              reticle_on_enemy;
    bool              aim_has_hit;
    float             aim_hit_x, aim_hit_y, aim_hit_z;
    float             return_yaw;   /* Outward street-facing yaw saved when entering any building */
    float             door_cd;      /* Cooldown preventing accidental double-tap / flash-loop through doors */

    /* Skyrim-Style Controller Layout & Remapper State */
    uint8_t      ctrl_preset;          /* 0=Skyrim (Xbox), 1=Classic Handheld, 2=Custom */
    uint32_t     ctrl_bind[ACT_COUNT]; /* PAPP_BTN_* bit per action */
    int8_t       ctrl_rebinding;       /* -1 = idle, 0..ACT_COUNT-1 = waiting for next pad press! */

    /* Perspone-SMO v1.0: Body Type, Start City, Main Storyline, Radial Dungeons & Compass Goal! */
    uint8_t      body_type;        /* 0 = Body 1 (Male), 1 = Body 2 (Female) */
    uint8_t      start_city;       /* 0..7 starting city index */
    uint8_t      story_stage;      /* 0..7 (0..6 = 7 City Seals, 7 = Big Bad Unlocked! Resets to 0 after victory!) */
    uint8_t      big_bad_clears;   /* Total times Malakor, The Hollow Sovereign was defeated */
    uint8_t      radial_done_mask; /* Bitmask (bits 0..5) of completed Remote Themed Radial Dungeons */
    uint8_t      active_goal;      /* 0 = Main Storyline, 1..6 = Radial Dungeon 0..5, 7 = Gotta Read Them All */
    uint64_t     plaques_found_mask;/* 48-bit mask of discovered brass plaques ("Gotta Read Them All"!) */
    uint8_t      follower_tickets; /* Guild Follower Tickets earned from plaque exploration (Archer/Fighter/Mage!) */
    uint8_t      plaque_reward_mask;/* Bitmask of already-claimed milestone/secret plaque ticket rewards */

    /* UI State */
    sp_ui_mode_t ui_mode;
    int          ui_cursor;
    int          ui_subcursor;
    int          active_npc;
    char         npc_reply[200];
    char         toast[96];
    float        toast_t;

    /* On-Screen Keyboard State */
    char kb_buf[60];
    int  kb_len;
    int  kb_row, kb_col;
    int  kb_target;     /* 0 = LAN/Party Chat, 1 = Ask NPC, 2 = LAN IP Entry, 3 = Player Name */

    /* Multiplayer LAN & AI Followers State */
    sp_lan_role_t lan_role;
    uint8_t       my_slot;
    uint32_t      my_client_uid;
    uint8_t       local_ip_bytes[4];
    char          local_ip_str[20];
    char          join_ip_str[20];
    char          lan_status[64];
    float         join_retry_t;
    sp_peer_t     peers[SP_MAX_PARTY];
    sp_lan_host_info_t discovered[SP_MAX_DISCOVERED];
    int           ndiscovered;

    sp_follower_t followers[SP_MAX_FOLLOWERS];
    sp_fstance_t  follower_stance;

    /* Touch / Input helpers */
    bool  touch_was_down;
    bool  pad_dragging;
    float pad_jx, pad_jy;
    bool  cam_dragging;
    int   cam_last_x;
    int   cam_last_y;
    int   cam_btn_dir;      /* -1 = <CAM held, +1 = CAM> held, 0 = none */
    uint32_t prev_btns;
    bool  quit_requested;
} sp_game_t;
