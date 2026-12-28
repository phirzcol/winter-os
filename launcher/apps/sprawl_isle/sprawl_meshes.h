/*
 * sprawl_meshes.h — Procedural textures & 3D mesh library for Sprawl Isle
 */
#pragma once

#include "e3d.h"

/* Registered texture slots (1..28, max E3D_MAX_TEXTURES = 40) */
enum {
    TEX_GRASS = 1,
    TEX_WILD_GRASS,
    TEX_SAND,
    TEX_OCEAN,
    TEX_PATH,
    TEX_FARM,
    TEX_WOOD_FLOOR,
    TEX_FOREST_FLOOR,
    TEX_CAVE_FLOOR,
    TEX_CASTLE_FLOOR,
    TEX_STONE_WALL,
    TEX_CAVE_WALL,
    TEX_CASTLE_WALL,
    TEX_TIMBER_WALL,
    /* Rich World Prop & Architectural Textures */
    TEX_PLASTER_CREAM,
    TEX_ROOF_RED,
    TEX_ROOF_BLUE,
    TEX_ROOF_GREEN,
    TEX_ROOF_BROWN,
    TEX_BARN_RED,
    TEX_MARBLE_STONE,
    TEX_BARK,
    TEX_LEAVES,
    TEX_PINE_NEEDLES,
    TEX_BLOSSOM,
    TEX_WILLOW_LEAVES,
    TEX_PORTAL_RUNE,
    TEX_WOOL,
    TEX_GROTTO_WALL,    /* Wet sea-carved coastal blue-slate rocky grotto wall (Merfolk Grotto!) */
    TEX_GROTTO_FLOOR,   /* Wet pebbled rocky grotto cave floor */
    TEX_MERFOLK_SCALE,  /* Iridescent sea-blue/teal overlapping fish-scale texture for Merfolk! */
    TEX_LAMIA_SCALE,    /* Desert sandstone-gold/amber diamondback serpent scales for Desert Lamia! */
    TEX_WHITEWASH,      /* Crisp sea-salt whitewashed island stucco w/ coastal sky-blue trim */
    TEX_TERRACOTTA,     /* Sun-baked terracotta clay roof tiles for Island Chalets */
    TEX_SP_BRICK,       /* Steampunk Theme: Riveted Victorian soot-brick w/ iron & brass bands */
    TEX_SP_COPPER,      /* Steampunk Theme: Oxidized verdigris copper riveted roof sheets */
    TEX_SP_BRASS,       /* Steampunk Theme: Burnished golden-bronze riveted brass paneling */
    TEX_ONSEN_TIMBER,   /* Onsen Theme: Dark hinoki cedar beams framing warm shoji paper lattice */
    TEX_ONSEN_ROOF,     /* Onsen Theme: Traditional curved charcoal-indigo Japanese kawara tiles */
    TEX_MED_TIMBER,     /* Medieval Theme: Half-timbered wattle-and-daub plaster w/ dark oak cross-bracing */
    TEX_MED_THATCH,     /* Medieval Theme: Woven golden medieval straw thatch roof */
    TEX_MED_SLATE,      /* Medieval Theme: Dark feudal slate roof shingles */
    TEX_DESERT_SANDSTONE,/* Egyptian/Middle East Theme: Carved golden sandstone w/ turquoise frieze */
    TEX_DESERT_DOME,    /* Egyptian/Middle East Theme: Alabaster & gold-banded dome / striped bazaar */
    TEX_TREE_TRUNK,     /* Woodland Theme: Giant fantasy living tree bark w/ mossy seams */
    TEX_GNOME_HULL,     /* Gnomish Space Station: Questionable patchwork riveted tin & copper hull! */
    TEX_SPARSE_PATH,    /* Sparse Path: Patchy dirt trail & stepping stones peeking through grass! */
    TEX_SWAMP_WALL,     /* Swamp Decay Theme: Rotting bog-oak planks & damp mossy mildew plaster */
    TEX_SWAMP_ROOF,     /* Swamp Decay Theme: Sagging decaying moss-choked dark roof shingles */
    TEX_TOMBSTONE,      /* Weathered carved graveyard granite w/ lichen & epitaph grooves */
    TEX_CLOCK_FACE,     /* Crisp Victorian cream clock dial w/ brass bezel, hour ticks & hands */
    TEX_WINDOW_WARM,    /* Arched mullioned window (sunlit leaded glass by day, warm amber glow at night!) */
    TEX_ROCKET_HULL,    /* Clean riveted iron & brushed copper rocket plating */
    TEX_OBELISK_GLYPH,  /* Carved Egyptian sandstone w/ horizontal hieroglyph bands */
    TEX_NOTICE_BOARD,   /* Framed timber notice board w/ pinned parchment quest flyers */
    TEX_SP_DOOR,        /* 64x64 Steampunk Double Riveted Brass Vault Door w/ iron frame & handles */
    TEX_SP_GEARS,       /* 64x64 Brick-Backed Interlocking Brass Gears, Steam Pipe & Pressure Gauge Relief */
    TEX_SLOT_LAST = TEX_SP_GEARS,
};

typedef struct {
    /* Playable Fantasy Hero Classes (Fighter, Archmage, Priestess, Paladin, Gadgeteer, Ranger, Boxer, Witch)
     * Armed (weapon out in front), Unarmed (arms relaxed down, no weapon), Walk Stride & 2-Stage Attacks! */
    e3d_mesh *hero_cls[8];
    e3d_mesh *hero_walk_l[8];
    e3d_mesh *hero_walk_r[8];
    e3d_mesh *hero_unarmed[8];
    e3d_mesh *hero_unarmed_wl[8];
    e3d_mesh *hero_unarmed_wr[8];
    e3d_mesh *hero_swing[8];
    e3d_mesh *hero_swing2[8];
    /* First-Person Foreground Angled Weapon / Bow / Staff / Dual-Fist / Witch Wand Viewmodels (Idle & Active!) */
    e3d_mesh *fp_weapon[8];
    e3d_mesh *fp_weapon_act[8];
    e3d_mesh *fp_katana;    /* Curved steel Katana first-person foreground blade! */
    e3d_mesh *katana_3p;    /* Curved steel Katana held in hero's hand in third-person! */
    /* 6 Distinct Named Island Community NPC Models */
    e3d_mesh *npc_cls[6];
    e3d_mesh *vampire;      /* Aristocratic Vampire Lord (pale face, fangs, crimson-lined black cape!) */
    e3d_mesh *zombie_npc;   /* Nocturnal Zombie Villager (olive-green undead villager, shambling arms!) */
    e3d_mesh *geisha;       /* Traditional Geisha Kimono Robes (crimson silk, gold obi, kanzashi updo!) */
    e3d_mesh *jp_man;       /* Traditional Japanese Period Men's Outfit (indigo haori, pleated hakama, topknot!) */
    e3d_mesh *baron;        /* Feudal Baron (fur-trimmed crimson royal cloak, gold chain, golden coronet!) */
    e3d_mesh *knight;       /* Plate-Armored Medieval Knight (plumed great-helm, shield, steel longsword!) */
    e3d_mesh *elf_girl;     /* Model 18: Woodland Elf Woman Archer (pointed ears, short skirt, recurve bow!) */
    e3d_mesh *elf_boy;      /* Model 19: Woodland Elf Man Archer (pointed ears, shorts, recurve bow!) */
    e3d_mesh *fairy_girl;   /* Model 20: Woodland Fairy Girl Archer (shimmering wings, short skirt, bow!) */
    e3d_mesh *fairy_boy;    /* Model 21: Woodland Fairy Boy Archer (shimmering wings, shorts, bow!) */
    e3d_mesh *lamia_woman;  /* Model 22: Egyptian Desert Lamia Woman (coiled golden-amber tail, asp crown!) */
    e3d_mesh *lamia_man;    /* Model 23: Egyptian Desert Lamia Man (coiled serpent tail, nemes headdress!) */
    e3d_mesh *gnome;        /* Model 24: Plucky Gnomish Rocket Engineer (short stature, brass goggles, pointy cap!) */
    e3d_mesh *bunny_girl;   /* Model 25: Trope Anime Bunny Girl Guild Receptionist (tall ears, bow-tie, vest, fluffy tail!) */
    e3d_mesh *guild_desk;   /* L-Shaped Oak Guild Reception Desk w/ Brass Bell, Open Ledgers, Inkwell & Quills */
    e3d_mesh *quest_board;  /* Large Wooden Guild Quest / Bounty Board w/ Pinned Parchments & World Map */
    e3d_mesh *weapon_rack;  /* Timber Wall Weapon Rack w/ Steel Swords, Spears & Battle-Axe */
    e3d_mesh *rug;          /* Warm Woven Geometric Guild Hall Floor Rug */
    e3d_mesh *tent;         /* A-frame outdoor canvas camp tent w/ wood poles & bedroll */
    e3d_mesh *throne;       /* Gothic crimson-velvet Vampire Throne on carved stone dais */
    e3d_mesh *coffin;       /* Ornate ebony & crimson-lined Vampire Coffin */
    e3d_mesh *cage;         /* Iron-barred dungeon Wolf Cage */
    e3d_mesh *torture_rack; /* Dungeon wooden stocks / torture rack & iron chains */
    e3d_mesh *stairs;       /* Carved stone multi-level castle staircase */
    e3d_mesh *wolf;         /* Snarling grey dungeon wolf inside Basement cages */
    e3d_mesh *ferry_boat;   /* Coastal wooden Ferry Sailboat w/ billowing sail & bow lantern */
    e3d_mesh *dock;         /* Timber Ferry Pier / Dock with pilings & harbor beacon lantern */
    e3d_mesh *ferryman;     /* Captain Barnacle (Ferryman standing at the stern helm!) */
    e3d_mesh *castle_wall;  /* 6m solid stone ring curtain wall with crenellated battlements */
    e3d_mesh *castle_tower; /* Massive square corner castle tower with battlements & crimson banner */
    e3d_mesh *castle_keep;  /* Towering central Gothic castle keep with battlements & twin spires */
    e3d_mesh *castle_gate;  /* Fortified twin-turret castle gatehouse with battlement bridge & archway */
    e3d_mesh *steampunk_entry; /* Surface Steampunk Underground Station archway w/ brass gears & pipes */
    e3d_mesh *ticket_booth;    /* Ornate brass-and-wood rail platform ticket booth */
    e3d_mesh *bench;           /* Wrought-iron & oak station waiting bench */
    e3d_mesh *rail_track;      /* 6m timber-tie & iron-rail track segment */
    e3d_mesh *train_loco;      /* Car 1: Open-top steam-powered rail cart w/ brass boiler & smokestack */
    e3d_mesh *train_car;       /* Car 2: Coupled open-top passenger rail cart w/ facing benches */
    e3d_mesh *conductor;       /* Brass-goggled Steam Train Engineer/Conductor (stays aboard!) */

    /* Steampunk Architectural Building Theme Collection (variant == 1 on any building!) */
    e3d_mesh *sp_coffee_shop;
    e3d_mesh *sp_gen_shop;
    e3d_mesh *sp_inn_ext;
    e3d_mesh *sp_barn;
    e3d_mesh *sp_shed;
    e3d_mesh *sp_kiosk;
    e3d_mesh *sp_cottage;
    e3d_mesh *sp_house_coastal;
    e3d_mesh *sp_house_chalet;
    e3d_mesh *sp_townhome;
    e3d_mesh *sp_guild_hall;
    e3d_mesh *sp_forge;
    e3d_mesh *sp_castle_keep;
    e3d_mesh *sp_lantern;
    /* Steampunk City Plaza & Street Decorations */
    e3d_mesh *sp_clock_tower;
    e3d_mesh *sp_gear_monument;
    e3d_mesh *sp_steam_pipe;
    e3d_mesh *sp_boiler_tank;

    /* Onsen / Japanese Hot Springs Resort Theme Collection (variant == 2 on buildings!) */
    e3d_mesh *on_inn_ext;
    e3d_mesh *on_coffee_shop;
    e3d_mesh *on_cottage;
    e3d_mesh *on_house_chalet;
    e3d_mesh *on_house_coastal;
    e3d_mesh *on_lantern;
    e3d_mesh *onsen_pool;
    e3d_mesh *onsen_torii;

    /* Medieval Fighter Village Theme Collection (variant == 3 on buildings!) */
    e3d_mesh *med_cottage;
    e3d_mesh *med_house_chalet;
    e3d_mesh *med_house_coastal;
    e3d_mesh *med_townhome;
    e3d_mesh *med_inn_ext;
    e3d_mesh *med_guild_hall;
    e3d_mesh *med_gen_shop;
    e3d_mesh *med_forge;
    e3d_mesh *med_coffee_shop;
    e3d_mesh *med_kiosk;
    e3d_mesh *med_barn;       /* Medieval Timber Horse Stables! */
    e3d_mesh *med_shed;
    e3d_mesh *med_lantern;
    e3d_mesh *horse[3];       /* 0=Chestnut Bay, 1=White Destrier, 2=Black Charger */
    e3d_mesh *med_banner;
    e3d_mesh *med_well;

    /* Fantasy Woodland Giant Tree-Trunk Apartments + Egyptian Desert Theme (variant==4) + Gnomish Aether Space! */
    e3d_mesh *tree_apt;       /* Massive Castle-Keep-sized 4-Story Giant Living Tree Apartment Building! */
    e3d_mesh *tree_bridge;    /* Elevated Timber & Rope Suspension Walkway between Giant Tree Apartments! */
    e3d_mesh *des_inn_ext;    /* Egyptian Domed Caravanserai Inn w/ Twin Minarets */
    e3d_mesh *des_gen_shop;   /* Middle Eastern Sun-Bazaar Spice & Silk Market */
    e3d_mesh *des_coffee_shop;/* Desert Oasis Cardamom & Roast Café */
    e3d_mesh *des_cottage;    /* Sandstone Courtyard Desert House 1 */
    e3d_mesh *des_house_chalet;/* Mudbrick & Turquoise Arch Desert House 2 */
    e3d_mesh *des_house_coastal;/* Domed Desert Oasis Villa 3 */
    e3d_mesh *des_lantern;    /* Egyptian Hanging Brass Crescent Street Lamp */
    e3d_mesh *obelisk;        /* Carved Golden Sandstone Egyptian Obelisk */
    e3d_mesh *pyramid;        /* Stepped Desert Sandstone Mini-Pyramid Shrine */
    e3d_mesh *launchpad;      /* Gnomish Gunpowder Launchpad Gantry & Scorched Blast Apron */
    e3d_mesh *rocket_full;    /* Sketchy Patchwork Metal Gunpowder Rocket (assembled!) */
    e3d_mesh *rocket_parts;   /* Partially Disassembled Rocket Hull being bolted back together by Gnomes! */
    e3d_mesh *airlock;        /* Questionable Gnomish Space Station Airlock / Return Escape Pod! */
    e3d_mesh *discworld;      /* Terry Pratchett-style Flat Discworld atop 4 Elephants & Great A'Tuin Star Turtle! */
    e3d_mesh *space_moon;     /* Glowing Cratered Orbiting Moon gliding past the Space Station viewport! */
    e3d_mesh *bridge;         /* 6m 3D Timber & Stone River Bridge Segment w/ Railings, Pilings & Lanterns! */

    /* Buildings & Village Props */
    e3d_mesh *coffee_shop;
    e3d_mesh *gen_shop;
    e3d_mesh *inn_ext;
    e3d_mesh *barn;
    e3d_mesh *shed;
    e3d_mesh *kiosk;
    e3d_mesh *cottage;       /* Island Village House Style 1: Half-Timber Green-Roof Cottage */
    e3d_mesh *house_coastal; /* Island Village House Style 2: Whitewashed Coastal Villa w/ Porch */
    e3d_mesh *house_chalet;  /* Island Village House Style 3: Stone & Cedar Terracotta Chalet */
    e3d_mesh *townhome;      /* Tall 2-story residential building */
    e3d_mesh *guild_hall;   /* Wide municipal / guild hall with pillars & banner */
    e3d_mesh *forge;        /* Blacksmith Forge & Works (stone furnace chimney + anvil sign!) */
    e3d_mesh *barrel_weap;  /* Starter Weapons Barrel (0G value blades & staves!) */
    e3d_mesh *barrel_armor; /* Starter Wearables Barrel (0G value tunics & shields!) */
    e3d_mesh *anvil;        /* Blacksmith iron anvil on oak stump & quench tub */
    e3d_mesh *spider_web;   /* Transparent 3D silk-strand cuttable spider web across corridors! */
    e3d_mesh *loot_pouch;   /* Dropped leather drawstring loot pouch with gold tie! */
    e3d_mesh *death_pack;   /* Dark Souls spirit satchel & planted blade grave marker! */
    e3d_mesh *coffee_table;
    e3d_mesh *crop_plot;
    e3d_mesh *dummy;
    e3d_mesh *obstacle_box;
    e3d_mesh *bed;
    e3d_mesh *double_bed;   /* Wide double bed with twin pillows for married couples! */
    e3d_mesh *chair;        /* Wooden chair with 4 distinct legs & slatted backrest */
    e3d_mesh *fireplace;    /* Stone hearth & chimney (animated flame + smoke + warm halo inside!) */
    e3d_mesh *dining_table; /* 4-legged wooden table set with ceramic plates, cups & meal */
    e3d_mesh *shelf;        /* Timber bookshelf / cupboard stocked with books & pottery */
    e3d_mesh *lantern;
    e3d_mesh *campfire;
    e3d_mesh *crystal_lamp;
    e3d_mesh *torch;        /* Iron floor/wall torch base (animated flame + smoke drawn on top!) */
    e3d_mesh *candle;       /* Brass 3-candle cluster base (animated mini-flames drawn on top!) */
    e3d_mesh *flame_sheet[4]; /* 4-frame crossed double-sided flame sheets (swapped every 4 frames!) */
    e3d_mesh *arch;
    e3d_mesh *portal;
    e3d_mesh *item_coffee;
    e3d_mesh *item_potion;
    e3d_mesh *item_torch;   /* Handheld Torch item (pickup & held in hero's off-hand when lit!) */
    e3d_mesh *plaque;       /* Small faceted brass square plaque */
    e3d_mesh *msg_post;     /* Crossroads Daily Fact / Wisdom Message Post */
    e3d_mesh *cave_entrance;/* Integrated rocky cave arch with timber frame, closed back & torch */

    /* Nature, Procedural Parametric Trees (Weber-Penn / L-Systems / Space Colonization) & Dungeon Props */
#define SP_TREE_VARIANTS 4
    e3d_mesh *tree[SP_TREE_VARIANTS];
    e3d_mesh *tree_lod;
    e3d_mesh *pine[SP_TREE_VARIANTS];
    e3d_mesh *pine_lod;
    e3d_mesh *palm[SP_TREE_VARIANTS];
    e3d_mesh *palm_lod;
    e3d_mesh *cherry_tree[SP_TREE_VARIANTS];
    e3d_mesh *cherry_tree_lod;
    e3d_mesh *willow_tree[SP_TREE_VARIANTS];
    e3d_mesh *willow_tree_lod;
    e3d_mesh *bush[SP_TREE_VARIANTS];
    e3d_mesh *bush_berries[SP_TREE_VARIANTS];
    e3d_mesh *bush_lod;
    e3d_mesh *herb_plant;   /* Ripe Seafoa Antidote Herb with bright cyan star blossom */
    e3d_mesh *herb_picked;  /* Harvested green shoots while regrowing */
    e3d_mesh *rock;
    e3d_mesh *stalagmite;
    e3d_mesh *crystal;
    e3d_mesh *pillar;

    /* Village & Wild Animals */
    e3d_mesh *animal_cat;
    e3d_mesh *animal_dog;
    e3d_mesh *animal_sheep;
    e3d_mesh *animal_chicken;
    e3d_mesh *animal_deer;
    e3d_mesh *animal_bird[3]; /* 0=Sky Hawk, 1=Woodland Songbird, 2=Desert Falcon */
    e3d_mesh *animal_bat;     /* Giant Swooping Gothic Vampire Bat (Southern Vampire Island!) */
    e3d_mesh *animal_crab;    /* Scuttling Red Coastal Beach Crab w/ snapping claws! */
    e3d_mesh *animal_seagull; /* Circling White & Grey Coastal Seagull overhead! */
    e3d_mesh *tombstone;      /* Weathered tilted graveyard stone w/ moss */
    e3d_mesh *tombstone_loved;/* Special clean carved stone w/ wildflower & candle for Monique - Loved Child */

    /* Swamp Decay Architectural Theme Collection (variant == 6 on Vampire Island!) */
    e3d_mesh *sw_cottage;
    e3d_mesh *sw_house_coastal;
    e3d_mesh *sw_house_chalet;
    e3d_mesh *sw_inn_ext;
    e3d_mesh *sw_gen_shop;
    e3d_mesh *sw_coffee_shop;
    e3d_mesh *sw_barn;
    e3d_mesh *sw_lantern;

    /* Enemies & Projectiles */
    e3d_mesh *slime;
    e3d_mesh *skel_sword;
    e3d_mesh *skel_archer;
    e3d_mesh *skel_mage;
    e3d_mesh *skel_big;
    e3d_mesh *mimic_closed;
    e3d_mesh *mimic_open;
    e3d_mesh *dk_sword;
    e3d_mesh *dk_xbow;
    e3d_mesh *dk_captain;
    e3d_mesh *dread_lancer;
    e3d_mesh *dread_lancer_charge;
    e3d_mesh *spider;       /* Lab Spider (8-legged venom spitter + arm swipe) */
    e3d_mesh *spider_mb;    /* Giant Brood Spider Mini-Boss */
    e3d_mesh *spider_boss;  /* Labrynth Spider Queen Boss */
    e3d_mesh *spider_w1[3]; /* Alternating 8-leg spider walk gait frame A (Regular/MB/Boss) */
    e3d_mesh *spider_w2[3]; /* Alternating 8-leg spider walk gait frame B (Regular/MB/Boss) */
    e3d_mesh *merman;       /* Water-pond Merman Warrior (Scaled Texture + Trident + Fish Tail) */
    e3d_mesh *merwoman;     /* Water-pond Merwoman Archer (Scaled Texture + Coral Bow + Fish Tail) */
    e3d_mesh *merfolk_mb;   /* Armored Merfolk Warlord Mini-Boss */
    e3d_mesh *merfolk_boss; /* Crowned Abyssal Merfolk Tide Lord Boss */
    e3d_mesh *lamia_m;      /* Desert Lamia Male Warrior (Snake-tail + Cobra Crest + Scimitar) */
    e3d_mesh *lamia_f;      /* Desert Lamia Female Archer (Snake-tail + Sand Bow + Cobra Hood) */
    e3d_mesh *lamia_mb;     /* Desert Lamia Warlord Mini-Boss */
    e3d_mesh *lamia_boss;   /* Desert Lamia Serpent Empress Boss */
    e3d_mesh *werewolf;     /* Shaggy Swamp Werewolf Beast w/ snout, glowing yellow eyes & claws */
    e3d_mesh *goblin;       /* Hunched Mossy-Green Swamp Goblin Raider w/ pointed ears & dagger */
    e3d_mesh *feral_zombie; /* Rotting Bog Feral Zombie (distinct hunched exposed-rib shroud look!) */
    e3d_mesh *big_bad;      /* Malakor, The Hollow Sovereign — Towering Pitch-Black Void Boss w/ Violet Eyes! */
    e3d_mesh *giant_wasp;   /* Oversized Yellow-Black Banded Hovering Giant Wasp w/ Translucent Wings & Stinger! */
    e3d_mesh *wood_dryad;   /* Ethereal Bark-and-Emerald Wood Dryad Spirit w/ Glowing Heartwood & Antler Crown! */
    e3d_mesh *horned_bunny; /* Fluffy White Isekai Almiraj Horned Bunny w/ Crimson Eyes & Sharp Gold Horn! */
    e3d_mesh *wolf_kobold;  /* Snarling Wolf-Headed Armored Kobold Raider w/ Spiked Iron Buckler & Polearm! */
    /* Off-Path Exploration & Bestiary Landmark Props */
    e3d_mesh *giant_carrot; /* Colossal Volcanic-Soil Giant Carrot w/ Lush Fronds (Carrotvale!) */
    e3d_mesh *standing_stone;/* Carved Rune Standing Stone Monolith w/ Glowing Arcane Sigil Band! */
    e3d_mesh *ambush_cart;  /* Overturned Roadside Merchant Wagon, Broken Wheels & Spilled Crates! */
    e3d_mesh *leaf_puzzle;  /* Mossy Rune Pedestal w/ Swirling Floating Golden-Leaf Puzzle Ring! */
    e3d_mesh *hack_node;    /* Steampunk Clockwork Brass Data-Relay Terminal w/ Twin Tesla Spires! */
    e3d_mesh *wasp_hive;    /* Papery Striped Giant Wasp Hive Mound! */
    e3d_mesh *lamia_nest;   /* Mossy Serpentine Stone Underground Lamia Nest Archway! */
    e3d_mesh *cw_wall_arc[3]; /* 3 Curved Steampunk City Wall Arcs (var=0 SW 38d, var=1 NW 122d, var=2 E/S 160d!) */
    e3d_mesh *arrow_3d;
    e3d_mesh *magic_bolt;
    e3d_mesh *venom_spit;   /* Glowing green-cyan spider venom glob */
    e3d_mesh *shock_ring;
} sp_meshes_t;

extern sp_meshes_t g_mesh;
extern e3d_sprite  g_smoke_spr[3];       /* 3 Bayer-dithered camera-facing rising smoke puff stages */
extern e3d_sprite  g_magic_spr[8][2];    /* 8 Class-Unique 24x24 Full-Color RGB565 Animated Magic/Slash Sprites! */
/* Krivanek et al. (2003) 4-Angle Pre-Baked Tree Impostors (0=Oak, 1=Pine, 2=Palm, 3=Cherry, 4=Willow) */
#define SP_TREE_IMP_SPECIES 5
#define SP_TREE_IMP_ANGLES  4
#define SP_TREE_IMP_SZ      48
extern e3d_sprite  g_tree_imp[SP_TREE_IMP_SPECIES][SP_TREE_IMP_ANGLES];
extern const float g_tree_imp_cy[SP_TREE_IMP_SPECIES];
extern const float g_tree_imp_wh[SP_TREE_IMP_SPECIES];

/* RiLoD / Krivanek 4-Angle Distant Clockwork Skyline Impostors (0=ClockTower, 1=Citadel, 2=GuildHall, 3=Boiler, 4=Rocket) */
#define SP_SKY_IMP_COUNT    5
#define SP_SKY_IMP_ANGLES   4
#define SP_SKY_IMP_SZ       64
extern e3d_sprite  g_sky_imp[SP_SKY_IMP_COUNT][SP_SKY_IMP_ANGLES];
extern const float g_sky_imp_cy[SP_SKY_IMP_COUNT];
extern const float g_sky_imp_wh[SP_SKY_IMP_COUNT];

/* Mid-Distance 4-Angle Baked Town-House Impostors (56x56, 12 species -> cuts Clockwork/Town draw cost >46m!) */
#define SP_HOUSE_IMP_COUNT  12
#define SP_HOUSE_IMP_ANGLES 4
#define SP_HOUSE_IMP_SZ     56
extern e3d_sprite  g_house_imp[SP_HOUSE_IMP_COUNT][SP_HOUSE_IMP_ANGLES];
extern const float g_house_imp_cy[SP_HOUSE_IMP_COUNT];
extern const float g_house_imp_wh[SP_HOUSE_IMP_COUNT];

void sp_meshes_init(e3d_t *e);
void sp_meshes_bind_textures(e3d_t *e);
void sp_meshes_apply_theme(e3d_t *e, uint8_t theme_id);
void sp_meshes_update_window_glow(e3d_t *e, float night_amt);
const char *sp_theme_name(uint8_t theme_id);
void sp_meshes_free(void);
