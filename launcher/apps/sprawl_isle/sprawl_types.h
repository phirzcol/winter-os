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
    UI_PAUSE,        /* Quick Pause / Controls / Return to Island */
    UI_CUSTOM_MAPS,  /* Load Custom .spmap Selector */
    UI_PARTY,        /* AI Party Followers & Stance Manager */
} sp_ui_mode_t;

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
    LOOT_COUNT,
};

typedef struct {
    const char *name;
    int         sell_price;
    bool        high_tier;
} sp_loot_def_t;

extern const sp_loot_def_t g_loot_defs[LOOT_COUNT];

/* ── World Grid Limits (Supports Small 64x48, Medium 96x60, Large 128x80!) ── */
#define SP_MAX_MAP_W  128
#define SP_MAX_MAP_H  80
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
} sp_prop_kind_t;

#define SP_MAX_PROPS   240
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

/* ── Island Community Chatbot NPCs (Up to 16 on Custom Maps!) ───────────── */
#define SP_NPC_COUNT     6
#define SP_MAX_NPCS      16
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
} sp_enemy_kind_t;

#define SP_MAX_ENEMIES 36

typedef struct {
    bool active;
    sp_enemy_kind_t kind;
    bool is_boss;
    bool is_wild;       /* Island wild edge respawner */
    float home_x, home_z;
    float x, y, z, yaw;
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
    uint8_t kind;       /* 0=arrow, 1=magic_bolt, 2=player_bolt, 3=shockwave_ring */
    bool from_player;
    float x, y, z;
    float vx, vz;
    float yaw;
    float life;
    float radius;
    int dmg;
} sp_proj_t;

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
    int        hp, max_hp;
    float      atk_cd;
    float      atk_anim;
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
    float cam_dist;
    int   hp, max_hp;
    int   level;
    int   xp;
    int   xp_next;
    int   monsters_slain;
    int   gold;
    int   coffee;
    int   potions;
    int   weapon_tier;      /* 0..3 */
    int   armor_tier;       /* 0..3 */
    sp_class_t hero_class;  /* 0..5: Fighter, Archmage, Priest, Paladin, Gadgeteer, Ranger */
    int   loot[LOOT_COUNT];
    int   missions_cleared[MSTYLE_COUNT][MDIFF_COUNT];
    float atk_anim;
    float atk_cd;
    float invuln_t;
    float sit_timer;
    int   sit_npc_id;       /* -1 if standing */

    /* Player own speech balloon */
    char  my_balloon[64];
    float my_balloon_t;

    /* Active Zone & Mission */
    sp_zone_t   zone;
    sp_mstyle_t mission_style;
    sp_mdiff_t  mission_diff;
    uint32_t    mission_seed;
    bool        mission_cleared;
    int         mission_enemies_left;
    float       return_x, return_z;

    /* World Tile Grid & Height (points to active zone, chunked up to 128x80!) */
    int     map_w, map_h;
    uint8_t tiles[SP_MAX_MAP_W * SP_MAX_MAP_H];
    float   heights[SP_MAX_MAP_W * SP_MAX_MAP_H];
    e3d_mesh *terrain_chunks[64];
    e3d_mesh *mid_chunks[64];   /* Preloaded finer 2x2 textured Mid-LOD chunks! */
    e3d_mesh *lod_chunks[64];   /* Preloaded ultra-cheap 4x4 untextured Far-LOD color-bleed chunks! */
    float   chunk_cx[64], chunk_cz[64];
    int     nchunks;
    e3d_mesh *ocean_mesh;

    /* Custom Map & Linked Seamless Regions (.spmap) */
    bool    is_custom_map;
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
    sp_npc_t   npcs[SP_MAX_NPCS];
    int        nnpcs;
    int        dlg_node;        /* active custom dialogue branch node (0..5) */
    sp_enemy_t enemies[SP_MAX_ENEMIES];
    sp_proj_t  projs[SP_MAX_PROJ];
    sp_float_t floats[SP_MAX_FLOATS];

    /* Time of Day & Weather */
    float        time_of_day;   /* 0.0 .. 24.0 */
    int          day_count;
    sp_weather_t weather;
    float        weather_timer;
    float        sim_time;
    float        fps;

    /* Display, Brightness & Audio Preferences (controlled cleanly inside MENU [M]) */
    int          render_scale;  /* 40, 50, 67, 78, 88, 100 */
    int          aa_mode;       /* 0 = Off, 1 = Edge AA */
    uint8_t      draw_dist;     /* 0 = Near, 1 = Mid, 2 = Full */
    uint8_t      fog_mode;      /* 0 = OFF, 1 = Near, 2 = Mid, 3 = Full */
    bool         far_lod;       /* true = Skyrim-style Far-LOD color bleed into fog */
    bool         show_fps;      /* toggleable in MENU [M] */
    uint8_t      brightness_lvl;/* 0=60%, 1=80%, 2=100%, 3=120%, 4=145% */
    int          audio_vol;     /* 0, 25, 50, 75, 100 */
    uint8_t      audio_mode;    /* 0=BGM+SFX, 1=SFX Only, 2=Music Only, 3=Mute */
    float        zone_banner_t; /* Top location title fades out after 30s */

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
    int   cam_btn_dir;      /* -1 = <CAM held, +1 = CAM> held, 0 = none */
    uint32_t prev_btns;
    bool  quit_requested;
} sp_game_t;
