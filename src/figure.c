/* figure.c - skeleton, poses, animation, face logic. Rendering lives in figdraw.c */
#include "figure.h"
#include "figure_priv.h"

/* ---------- pose table ---------- */

typedef struct { const char *name; jointpose p; emotion emo; bool set_emo; } posedef;

#define P(...) { { __VA_ARGS__ } }
/* order: ROOT TORSO HEAD  SH0 SH1  EL0 EL1  HIP0 HIP1  KN0 KN1  FT0 FT1 */
static const posedef k_poses[] = {
    { "stand",      P(0, 0.02f, 0,     -0.14f, 0.14f,  0.10f, -0.10f,  -0.05f, 0.05f,  0, 0,      0, 0), 0, false },
    { "sit",        P(0, 0.00f, 0,      0.05f, 0.12f,  1.30f, 1.40f,    1.48f, 1.55f,  1.48f, 1.55f, 0, 0), 0, false },
    { "sit_floor",  P(0, -0.10f, 0,    -0.55f, 0.55f,  0.20f, -0.20f,   1.60f, 1.70f,  0.08f, 0.16f, -0.2f, -0.2f), 0, false },
    { "kneel",      P(0, 0.02f, 0,      0.10f, 0.20f,  1.20f, 1.30f,    0.20f, 0.35f,  2.60f, 2.70f, 0, 0), 0, false },
    { "lie",        P(1.5708f, 0, 0,   -0.10f, 0.10f,  0.12f, -0.12f,   -0.04f, 0.04f,  0, 0,      -0.2f, -0.2f), 0, false },
    { "sleep",      P(1.5708f, 0, 0.05f, 0.05f, 0.20f, 0.50f, 0.30f,    0.10f, 0.15f,  0.35f, 0.5f, -0.2f, -0.2f), EMO_SLEEPY, true },
    { "crouch",     P(0, 0.35f, 0.05f,  0.45f, 0.55f,  0.90f, 0.70f,    1.05f, 1.15f,  2.05f, 2.15f, 0, 0), 0, false },
    { "hug_self",   P(0, 0.05f, 0.05f,  0.10f, 0.35f,  2.60f, 3.45f,   -0.05f, 0.05f,  0, 0,      0, 0), 0, false },
    { "arms_up",    P(0, -0.05f, -0.05f, -2.75f, 2.75f, 0.0f, 0.0f,    -0.05f, 0.05f,  0, 0,      0, 0), EMO_HAPPY, true },
    { "point",      P(0, 0.02f, 0,     -0.14f, 1.45f,  0.10f, 0.00f,   -0.05f, 0.05f,  0, 0,      0, 0), 0, false },
    { "think",      P(0, 0.05f, 0.12f, -0.14f, 0.35f,  0.10f, 3.00f,   -0.05f, 0.05f,  0, 0,      0, 0), 0, false },
    { "hands_hips", P(0, -0.02f, 0,    -0.75f, 0.75f, -1.55f, 1.55f,   -0.08f, 0.08f,  0, 0,      0, 0), EMO_SMUG, true },
    { "bow",        P(0, 0.95f, 0.25f,  0.10f, 0.15f,  0.10f, 0.10f,   -0.02f, 0.02f,  0, 0,      0, 0), 0, false },
    { "sad",        P(0, 0.14f, 0.30f, -0.04f, 0.04f,  0.10f, -0.10f,  -0.03f, 0.03f,  0, 0,      0, 0), EMO_SAD, true },
    { "shrug",      P(0, 0, 0.10f,     -0.65f, 0.65f, -0.95f, 0.95f,   -0.05f, 0.05f,  0, 0,      0, 0), 0, false },
    { "lean",       P(0, 0.22f, 0.05f, -0.10f, 0.40f,  0.20f, 0.30f,   -0.15f, 0.20f,  0, 0,      0, 0), 0, false },
    { "dangle",     P(0, -0.04f, 0.10f, -2.30f, 2.30f, 0.30f, -0.30f,   0.10f, -0.08f, 0.35f, 0.25f, 0.3f, 0.3f), EMO_SURPRISED, true },
    { "hold",       P(0, 0.02f, 0,     -0.14f, 0.85f,  0.10f, 1.10f,   -0.05f, 0.05f,  0, 0,      0, 0), 0, false },
};
#undef P
#define NPOSES ((int)(sizeof k_poses / sizeof k_poses[0]))

const char *figure_pose_names(void)
{
    return "stand sit sit_floor kneel lie sleep crouch hug_self arms_up point think hands_hips bow sad shrug lean hold dangle";
}
const char *figure_anim_names(void)
{
    return "wave dance stretch yawn clap nod shake_head laugh bow_down jump spin cheer poke";
}

/* ---------- emotions ---------- */

typedef struct { const char *name; float brow, tilt, smile, mouth, eye, blush, hearts; bool wink; } emodef;
static const emodef k_emos[EMO_COUNT] = {
    [EMO_NEUTRAL]   = { "neutral",   0.0f,  0.0f, 0.20f, 0.0f,  1.00f, 0.0f, 0 },
    [EMO_HAPPY]     = { "happy",     0.3f,  0.0f, 0.95f, 0.20f, 1.00f, 0.25f, 0 },
    [EMO_SAD]       = { "sad",      -0.1f,  0.9f,-0.80f, 0.0f,  0.85f, 0.0f, 0 },
    [EMO_ANGRY]     = { "angry",    -0.4f, -1.0f,-0.60f, 0.10f, 0.85f, 0.0f, 0 },
    [EMO_SURPRISED] = { "surprised", 1.0f,  0.0f, 0.00f, 0.85f, 1.15f, 0.0f, 0 },
    [EMO_SLEEPY]    = { "sleepy",   -0.1f,  0.2f, 0.10f, 0.0f,  0.18f, 0.1f, 0 },
    [EMO_BLUSH]     = { "blush",     0.1f,  0.4f, 0.45f, 0.0f,  0.90f, 1.0f, 0 },
    [EMO_LOVE]      = { "love",      0.3f,  0.0f, 0.95f, 0.15f, 1.00f, 0.7f, 1 },
    [EMO_SMUG]      = { "smug",     -0.2f, -0.3f, 0.75f, 0.0f,  0.65f, 0.0f, 0 },
    [EMO_WINK]      = { "wink",      0.3f,  0.0f, 0.95f, 0.15f, 1.00f, 0.15f, 0, true },
    [EMO_WORRIED]   = { "worried",   0.2f,  1.0f,-0.30f, 0.05f, 1.00f, 0.0f, 0 },
    [EMO_LAUGH]     = { "laugh",     0.4f,  0.0f, 1.00f, 0.90f, 0.22f, 0.3f, 0 },
};

const char *figure_emotion_names(void)
{
    return "neutral happy sad angry surprised sleepy blush love smug wink worried laugh";
}
const char *figure_emotion_name(emotion e) { return (e >= 0 && e < EMO_COUNT) ? k_emos[e].name : "neutral"; }

bool figure_set_emotion(figure *f, const char *name)
{
    for (int i = 0; i < EMO_COUNT; i++) {
        if (str_ieq(name, k_emos[i].name)) { f->emo = (emotion)i; return true; }
    }
    /* a few synonyms small models like */
    static const struct { const char *a; emotion e; } syn[] = {
        { "smile", EMO_HAPPY }, { "joy", EMO_HAPPY }, { "excited", EMO_HAPPY }, { "glad", EMO_HAPPY },
        { "cry", EMO_SAD }, { "upset", EMO_SAD }, { "mad", EMO_ANGRY }, { "annoyed", EMO_ANGRY },
        { "shock", EMO_SURPRISED }, { "shocked", EMO_SURPRISED }, { "surprise", EMO_SURPRISED },
        { "tired", EMO_SLEEPY }, { "sleep", EMO_SLEEPY }, { "shy", EMO_BLUSH }, { "embarrassed", EMO_BLUSH },
        { "heart", EMO_LOVE }, { "cute", EMO_LOVE }, { "cheeky", EMO_SMUG }, { "proud", EMO_SMUG },
        { "anxious", EMO_WORRIED }, { "scared", EMO_WORRIED }, { "nervous", EMO_WORRIED },
        { "lol", EMO_LAUGH }, { "laughing", EMO_LAUGH }, { "calm", EMO_NEUTRAL }, { "normal", EMO_NEUTRAL },
    };
    for (size_t i = 0; i < sizeof syn / sizeof syn[0]; i++)
        if (str_ieq(name, syn[i].a)) { f->emo = syn[i].e; return true; }
    return false;
}

/* ---------- math ---------- */

vec2 fig_rotv(vec2 v, float r)
{
    float c = cosf(r), s = sinf(r);
    return v2(v.x * c + v.y * s, -v.x * s + v.y * c);
}

static float smoothstepf(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }

/* ---------- init ---------- */

void figure_init(figure *f, float x, float ground_y, float scale)
{
    memset(f, 0, sizeof *f);
    f->x = x;
    f->ground_y = ground_y;
    f->scale = scale;
    f->face = f->face_target = 1;
    f->dir = 1;
    f->mode = FM_FREE;
    outfit_default(&f->of);
    figure_set_pose(f, "stand");
    memcpy(f->j, f->base.v, sizeof f->j);
    memcpy(f->jt, f->base.v, sizeof f->jt);
    f->emo = EMO_NEUTRAL;
    f->eye_cur = 1;
    f->next_blink = 2.5f;
    f->pelvis_pos = v2(x, ground_y - 80 * scale);
    fig_update_skeleton(f, 0);
    f->pelvis_pos.y = f->sk.pelvis.y;
}

bool figure_set_pose(figure *f, const char *name)
{
    for (int i = 0; i < NPOSES; i++) {
        if (str_ieq(name, k_poses[i].name)) {
            f->base = k_poses[i].p;
            str_copy(f->pose_name, sizeof f->pose_name, k_poses[i].name);
            if (k_poses[i].set_emo) f->emo = k_poses[i].emo;
            else if (f->emo == EMO_SLEEPY && strcmp(k_poses[i].name, "sleep") != 0) f->emo = EMO_NEUTRAL;
            return true;
        }
    }
    static const struct { const char *a; const char *b; } syn[] = {
        { "sitting", "sit" }, { "sit_down", "sit" }, { "sit_chair", "sit" }, { "seat", "sit" },
        { "floor", "sit_floor" }, { "sit_ground", "sit_floor" }, { "lying", "lie" }, { "lie_down", "lie" },
        { "laying", "lie" }, { "sleeping", "sleep" }, { "idle", "stand" }, { "standing", "stand" },
        { "squat", "crouch" }, { "hug", "hug_self" }, { "cross_arms", "hug_self" }, { "arms_crossed", "hug_self" },
        { "hands_up", "arms_up" }, { "pointing", "point" }, { "thinking", "think" }, { "akimbo", "hands_hips" },
        { "bow_down", "bow" }, { "sadly", "sad" }, { "kneeling", "kneel" },
    };
    for (size_t i = 0; i < sizeof syn / sizeof syn[0]; i++)
        if (str_ieq(name, syn[i].a)) return figure_set_pose(f, syn[i].b);
    return false;
}

/* ---------- queries ---------- */

bool figure_is_lying(const figure *f) { return fabsf(f->base.v[J_ROOT]) > 1.0f; }
bool figure_is_sitting(const figure *f) { return f->base.v[J_HIP1] > 1.2f && f->base.v[J_KN1] > 1.2f; }

vec2 figure_hand_pos(const figure *f, int hand) { return f->sk.hand[hand ? 1 : 0]; }

/* ---------- skeleton ---------- */

typedef struct { vec2 p; float r; } contact;

void fig_update_skeleton(figure *f, float dt)
{
    const float *j = f->j;
    float rr = -j[J_ROOT];
    float tr = -(j[J_ROOT] + j[J_TORSO]);
    float hr = -(j[J_ROOT] + j[J_TORSO] + j[J_HEAD]);

    vec2 L_pelvis = v2(0, 0);
    vec2 up_t = fig_rotv(v2(0, -1), tr);
    vec2 L_chest = v2mul(up_t, U_TORSO);
    vec2 L_neck = v2add(L_chest, v2mul(up_t, U_NECK));
    vec2 up_h = fig_rotv(v2(0, -1), hr);
    vec2 L_head = v2add(L_neck, v2mul(up_h, U_HEAD_R * 0.80f));
    vec2 L_sh[2], L_el[2], L_hand[2], L_hip[2], L_kn[2], L_an[2], L_toe[2], L_heel[2];
    for (int i = 0; i < 2; i++) {
        /* limb 0 sits on screen-left when facing right (swings back, the NEAR limb in the 3/4 view, drawn last);
         * limb 1 sits on the facing side (swings forward, the far limb, drawn first). Poses rely on this. */
        float side = i == 0 ? -1.0f : 1.0f;
        L_sh[i] = v2add(v2sub(L_chest, v2mul(up_t, 4)), fig_rotv(v2(side * U_SH_W, 0), tr));
        float a1 = rr + j[J_SH0 + i];
        L_el[i] = v2dir(L_sh[i], a1, U_UARM);
        L_hand[i] = v2dir(L_el[i], a1 + j[J_EL0 + i], U_FARM);
        L_hip[i] = fig_rotv(v2(side * U_HIP_W, 0), rr);
        float a2 = rr + j[J_HIP0 + i];
        L_kn[i] = v2dir(L_hip[i], a2, U_THIGH);
        float a3 = a2 - j[J_KN0 + i];
        L_an[i] = v2dir(L_kn[i], a3, U_SHIN);
        float a4 = a3 + (float)M_PI / 2 + j[J_FT0 + i];
        L_toe[i] = v2dir(L_an[i], a4, U_FOOT);
        L_heel[i] = v2dir(L_an[i], a4 + (float)M_PI, 4.0f);
    }

    /* contact points to find the support height */
    contact cp[24];
    int nc = 0;
    cp[nc++] = (contact){ L_pelvis, 14 };
    cp[nc++] = (contact){ L_chest, 15 };
    cp[nc++] = (contact){ L_head, U_HEAD_R * 0.95f };
    for (int i = 0; i < 2; i++) {
        cp[nc++] = (contact){ L_el[i], 6 };
        cp[nc++] = (contact){ L_hand[i], 6 };
        cp[nc++] = (contact){ L_kn[i], 8 };
        cp[nc++] = (contact){ L_an[i], 7 };
        cp[nc++] = (contact){ L_toe[i], 6 };
        cp[nc++] = (contact){ L_heel[i], 5 };
    }
    float maxy = -1e9f;
    for (int i = 0; i < nc; i++) maxy = fmaxf(maxy, cp[i].p.y + cp[i].r);

    float s = f->scale;
    float target_y = f->ground_y - f->lift * s - maxy * s;

    if (f->mode == FM_FREE) {
        if (!f->pelvis_pos_valid) { f->pelvis_pos = v2(f->x, target_y); f->pelvis_pos_valid = true; }
        f->pelvis_pos.x = f->x;
        if (f->pelvis_pos.y < target_y - 0.5f) {           /* above the ground: fall */
            static float vy;                               /* single figure only */
            vy += 3200.0f * dt;
            f->pelvis_pos.y += vy * dt;
            if (f->pelvis_pos.y >= target_y) { f->pelvis_pos.y = target_y; vy = 0; }
        } else {
            float k = fminf(1.0f, dt * 30.0f);
            f->pelvis_pos.y += (target_y - f->pelvis_pos.y) * k;
            if (dt <= 0) f->pelvis_pos.y = target_y;
        }
    } else if (f->mode == FM_ANCHORED) {
        float k = fminf(1.0f, dt * 9.0f);
        if (dt <= 0) k = 1;
        f->pelvis_pos.x += (f->anchor.x - f->pelvis_pos.x) * k;
        f->pelvis_pos.y += (f->anchor.y - f->pelvis_pos.y) * k;
        f->x = f->pelvis_pos.x;
    } else {   /* carried: hang below the hand position */
        float k = fminf(1.0f, dt * 14.0f);
        if (dt <= 0) k = 1;
        f->pelvis_pos.x += (f->anchor.x - f->pelvis_pos.x) * k;
        f->pelvis_pos.y += (f->anchor.y - f->pelvis_pos.y) * k;
        f->x = f->pelvis_pos.x;
    }

    skeleton *sk = &f->sk;
    vec2 o = f->pelvis_pos;
    float d = (float)f->dir;
#define W(p) v2(o.x + (p).x * d * s, o.y + (p).y * s)
    sk->s = s;
    sk->pelvis = W(L_pelvis);
    sk->chest = W(L_chest);
    sk->neck = W(L_neck);
    sk->head = W(L_head);
    for (int i = 0; i < 2; i++) {
        sk->shoulder[i] = W(L_sh[i]);
        sk->elbow[i] = W(L_el[i]);
        sk->hand[i] = W(L_hand[i]);
        sk->hip[i] = W(L_hip[i]);
        sk->knee[i] = W(L_kn[i]);
        sk->ankle[i] = W(L_an[i]);
        sk->toe[i] = W(L_toe[i]);
        sk->heel[i] = W(L_heel[i]);
    }
#undef W
    sk->head_rot = d * (j[J_ROOT] + j[J_TORSO] + j[J_HEAD]);
    sk->torso_rot = d * (j[J_ROOT] + j[J_TORSO]);
}

/* ---------- control ---------- */

void figure_face_dir(figure *f, int dir) { f->face_target = dir < 0 ? -1.0f : 1.0f; }

void figure_walk_to(figure *f, float x, bool run)
{
    f->walking = true;
    f->walk_target = x;
    f->running = run;
    f->walk_speed = (run ? 330.0f : 130.0f) * (f->scale / 1.4f);
    if (fabsf(x - f->x) > 2) figure_face_dir(f, x > f->x ? 1 : -1);
}
bool figure_arrived(const figure *f) { return !f->walking; }
void figure_stop_walk(figure *f) { f->walking = false; }

void figure_anchor_to(figure *f, vec2 pelvis_world)
{
    f->mode = FM_ANCHORED;
    f->anchor = pelvis_world;
    f->walking = false;
}
void figure_release(figure *f)
{
    if (f->mode != FM_FREE) { f->mode = FM_FREE; }
}
void figure_set_talking(figure *f, bool t) { f->talking = t; }
void figure_look_at(figure *f, bool valid, vec2 world) { f->look_valid = valid; f->look_target = world; }

bool figure_anim_busy(const figure *f) { return f->anim_active; }
void figure_stop_anim(figure *f) { f->anim_active = false; f->lift = 0; }

typedef struct { const char *name; float dur; } animdef;
static const animdef k_anims[] = {
    { "wave", 2.2f }, { "dance", 3.6f }, { "stretch", 3.0f }, { "yawn", 2.6f }, { "clap", 2.0f },
    { "nod", 1.2f }, { "shake_head", 1.3f }, { "laugh", 2.4f }, { "bow_down", 2.0f }, { "jump", 0.8f },
    { "spin", 0.9f }, { "cheer", 2.0f }, { "poke", 0.55f },
};

bool figure_play_anim(figure *f, const char *name, int loops)
{
    static const struct { const char *a; const char *b; } syn[] = {
        { "hello", "wave" }, { "greet", "wave" }, { "waving", "wave" }, { "dancing", "dance" },
        { "stretching", "stretch" }, { "clapping", "clap" }, { "bow", "bow_down" }, { "hop", "jump" },
        { "twirl", "spin" }, { "turn_around", "spin" }, { "nodding", "nod" }, { "yes", "nod" }, { "no", "shake_head" },
        { "shake", "shake_head" }, { "giggle", "laugh" }, { "laughing", "laugh" }, { "yawning", "yawn" },
    };
    for (size_t i = 0; i < sizeof syn / sizeof syn[0]; i++)
        if (str_ieq(name, syn[i].a)) { name = syn[i].b; break; }
    for (size_t i = 0; i < sizeof k_anims / sizeof k_anims[0]; i++) {
        if (str_ieq(name, k_anims[i].name)) {
            str_copy(f->anim_name, sizeof f->anim_name, k_anims[i].name);
            f->anim_dur = k_anims[i].dur;
            f->anim_t = 0;
            f->anim_loops_left = loops < 1 ? 1 : (loops > 20 ? 20 : loops);
            f->anim_active = true;
            return true;
        }
    }
    return false;
}

void figure_jump(figure *f) { figure_play_anim(f, "jump", 1); }

/* ---------- animation overlays ---------- */

static float env(float t, float dur, float in, float out)
{
    float a = smoothstepf(t / in);
    float b = smoothstepf((dur - t) / out);
    return fminf(a, b);
}

/* modifies the joint targets jt[] (already holding the base pose) */
static void apply_anim(figure *f, float *jt, float t, float dur)
{
    const char *n = f->anim_name;
    float e = env(t, dur, 0.25f, 0.30f);
    if (strcmp(n, "wave") == 0) {
        jt[J_SH1] = lerpf(jt[J_SH1], 2.45f, e);
        jt[J_EL1] = lerpf(jt[J_EL1], 0.30f + 0.55f * sinf(t * 13.0f), e);
        jt[J_HEAD] += 0.10f * e;
        jt[J_TORSO] += 0.03f * e * sinf(t * 6.5f);
    } else if (strcmp(n, "dance") == 0) {
        float w = t * 6.2f;
        jt[J_TORSO] += e * 0.12f * sinf(w);
        jt[J_HEAD] += e * 0.18f * sinf(w + 1.0f);
        jt[J_SH0] = lerpf(jt[J_SH0], -1.7f - 0.7f * sinf(w), e);
        jt[J_SH1] = lerpf(jt[J_SH1], 1.7f + 0.7f * sinf(w + (float)M_PI), e);
        jt[J_EL0] = lerpf(jt[J_EL0], 0.5f * sinf(w + 0.5f), e);
        jt[J_EL1] = lerpf(jt[J_EL1], 0.5f * sinf(w + 2.0f), e);
        jt[J_HIP0] += e * 0.35f * sinf(w);
        jt[J_HIP1] += e * 0.35f * sinf(w + (float)M_PI);
        jt[J_KN0] += e * (0.5f + 0.5f * sinf(w));
        jt[J_KN1] += e * (0.5f + 0.5f * sinf(w + (float)M_PI));
        f->lift = e * 5.0f * fabsf(sinf(w));
        f->smile_boost = e;
    } else if (strcmp(n, "stretch") == 0) {
        jt[J_SH0] = lerpf(jt[J_SH0], -2.85f, e);
        jt[J_SH1] = lerpf(jt[J_SH1], 2.85f, e);
        jt[J_EL0] = lerpf(jt[J_EL0], 0.15f * sinf(t * 7), e);
        jt[J_EL1] = lerpf(jt[J_EL1], -0.15f * sinf(t * 7), e);
        jt[J_TORSO] += -0.22f * e;
        jt[J_HEAD] += -0.25f * e;
        f->mouth_boost = 0.7f * e * smoothstepf((t - 0.8f) / 0.4f) * smoothstepf((dur - t - 0.5f) / 0.3f);
        f->eye_squint = 0.7f * e;
    } else if (strcmp(n, "yawn") == 0) {
        jt[J_SH1] = lerpf(jt[J_SH1], 0.55f, e);
        jt[J_EL1] = lerpf(jt[J_EL1], 2.55f, e);
        jt[J_HEAD] += -0.15f * e;
        f->mouth_boost = e * 1.0f;
        f->eye_squint = 0.8f * e;
    } else if (strcmp(n, "clap") == 0) {
        float c = 0.22f * sinf(t * 17.0f);
        jt[J_SH0] = lerpf(jt[J_SH0], 0.70f + c, e);
        jt[J_SH1] = lerpf(jt[J_SH1], 0.95f - c, e);
        jt[J_EL0] = lerpf(jt[J_EL0], 1.00f, e);
        jt[J_EL1] = lerpf(jt[J_EL1], -0.15f, e);
        f->smile_boost = e;
    } else if (strcmp(n, "nod") == 0) {
        jt[J_HEAD] += e * 0.28f * sinf(t * 9.0f);
        jt[J_TORSO] += e * 0.03f * sinf(t * 9.0f);
    } else if (strcmp(n, "shake_head") == 0) {
        f->face_shake = e * sinf(t * 12.0f);
        jt[J_HEAD] += e * 0.05f * sinf(t * 12.0f);
    } else if (strcmp(n, "laugh") == 0) {
        jt[J_TORSO] += e * 0.07f * sinf(t * 19.0f);
        jt[J_HEAD] += e * (-0.18f + 0.06f * sinf(t * 19.0f));
        jt[J_SH1] = lerpf(jt[J_SH1], 0.45f, e);
        jt[J_EL1] = lerpf(jt[J_EL1], 1.9f, e);
        jt[J_SH0] = lerpf(jt[J_SH0], -0.45f, e);
        jt[J_EL0] = lerpf(jt[J_EL0], 1.9f, e);
        f->lift = e * 1.5f * fabsf(sinf(t * 19.0f));
        f->mouth_boost = e * (0.7f + 0.3f * sinf(t * 19.0f));
        f->smile_boost = e;
        f->eye_squint = 0.8f * e;
    } else if (strcmp(n, "bow_down") == 0) {
        float b = sinf(clampf(t / dur, 0, 1) * (float)M_PI);
        b = smoothstepf(b * 1.4f);
        jt[J_TORSO] = lerpf(jt[J_TORSO], 1.0f, b);
        jt[J_HEAD] = lerpf(jt[J_HEAD], 0.3f, b);
    } else if (strcmp(n, "jump") == 0) {
        float u = t / dur;
        if (u < 0.2f) {                              /* crouch */
            float c = smoothstepf(u / 0.2f);
            jt[J_HIP0] += 0.9f * c; jt[J_HIP1] += 0.9f * c; jt[J_KN0] += 1.8f * c; jt[J_KN1] += 1.8f * c;
            jt[J_TORSO] += 0.25f * c;
            jt[J_SH0] += -0.4f * c; jt[J_SH1] += 0.4f * c;
        } else if (u < 0.85f) {                      /* flight */
            float a = (u - 0.2f) / 0.65f;
            f->lift = 4.0f * 55.0f * a * (1 - a);
            jt[J_HIP0] += 0.35f; jt[J_HIP1] += 0.2f; jt[J_KN0] += 0.9f; jt[J_KN1] += 0.7f;
            jt[J_SH0] = -2.4f; jt[J_SH1] = 2.4f;
            jt[J_TORSO] -= 0.05f;
        } else {                                     /* landing */
            float c = smoothstepf((1 - u) / 0.15f);
            jt[J_HIP0] += 0.7f * c; jt[J_HIP1] += 0.7f * c; jt[J_KN0] += 1.4f * c; jt[J_KN1] += 1.4f * c;
            jt[J_TORSO] += 0.2f * c;
        }
    } else if (strcmp(n, "spin") == 0) {
        float u = t / dur;
        f->face_force = true;
        f->face_forced = cosf(u * 2.0f * (float)M_PI);
        jt[J_SH0] = -1.3f; jt[J_SH1] = 1.3f;
        jt[J_EL0] = 0.0f; jt[J_EL1] = 0.0f;
        f->lift = 6.0f * sinf(u * (float)M_PI);
        f->smile_boost = 1;
    } else if (strcmp(n, "cheer") == 0) {
        float w = t * 11.0f;
        jt[J_SH0] = lerpf(jt[J_SH0], -2.7f + 0.15f * sinf(w), e);
        jt[J_SH1] = lerpf(jt[J_SH1], 2.7f - 0.15f * sinf(w), e);
        jt[J_EL0] = lerpf(jt[J_EL0], 0.2f, e);
        jt[J_EL1] = lerpf(jt[J_EL1], -0.2f, e);
        f->lift = e * 14.0f * fabsf(sinf(w * 0.5f));
        jt[J_KN0] += e * 0.5f * (1 - fabsf(sinf(w * 0.5f)));
        jt[J_KN1] += e * 0.5f * (1 - fabsf(sinf(w * 0.5f)));
        jt[J_HIP0] += e * 0.25f; jt[J_HIP1] += e * 0.25f;
        f->smile_boost = e;
    } else if (strcmp(n, "poke") == 0) {
        float u = t / dur;
        float k = sinf(u * (float)M_PI) * (1 - u);
        jt[J_TORSO] += -0.25f * k;
        jt[J_HEAD] += 0.25f * k;
        jt[J_SH0] += -0.5f * k; jt[J_SH1] += 0.5f * k;
        f->surprise_boost = k;
    }
}

void figure_poke(figure *f, body_part part)
{
    if (f->anim_active && strcmp(f->anim_name, "poke") != 0) return;   /* don't interrupt a real animation */
    figure_play_anim(f, "poke", 1);
    f->react_t = 0.9f;
    f->react_blush = (part == PART_HEAD) ? 0.5f : 0.0f;
}

/* ---------- walking ---------- */

static void apply_walk(figure *f, float *jt, float blend)
{
    float ph = f->walk_phase;
    float run = f->running ? 1.0f : 0.0f;
    float A = lerpf(0.55f, 0.95f, run);
    float K = lerpf(0.95f, 1.7f, run);
    for (int i = 0; i < 2; i++) {
        float phi = ph + (float)i * (float)M_PI;
        float swing = sinf(phi);
        float lift = fmaxf(0.0f, cosf(phi));
        jt[J_HIP0 + i] = lerpf(jt[J_HIP0 + i], A * swing + (i ? 0.04f : -0.04f), blend);
        jt[J_KN0 + i] = lerpf(jt[J_KN0 + i], K * lift + 0.08f, blend);
        jt[J_FT0 + i] = lerpf(jt[J_FT0 + i], -0.3f * lift, blend);
        float as = lerpf(0.55f, 1.0f, run);
        jt[J_SH0 + i] = lerpf(jt[J_SH0 + i], -as * sinf(phi) + (i ? 0.1f : -0.1f), blend);
        jt[J_EL0 + i] = lerpf(jt[J_EL0 + i], lerpf(0.25f, 1.4f, run) + 0.25f * lift, blend);
    }
    jt[J_TORSO] = lerpf(jt[J_TORSO], lerpf(0.06f, 0.28f, run), blend);
    jt[J_HEAD] = lerpf(jt[J_HEAD], -lerpf(0.0f, 0.12f, run) + 0.03f * sinf(ph * 2.0f), blend);
}

/* ---------- main update ---------- */

static void update_face(figure *f, float dt, bool mouse_valid, vec2 mouse)
{
    const emodef *e = &k_emos[f->emo];
    float k = fminf(1.0f, dt * 9.0f);

    /* reflex overrides (poke) */
    float surprise = f->surprise_boost;
    float t_brow = e->brow, t_tilt = e->tilt, t_smile = e->smile, t_mouth = e->mouth;
    float t_eye = e->eye, t_blush = e->blush;
    t_brow = lerpf(t_brow, 1.0f, surprise);
    t_mouth = fmaxf(t_mouth, 0.6f * surprise);
    t_blush = fmaxf(t_blush, f->react_blush * clampf(f->react_t * 2.0f, 0, 1));
    t_smile = clampf(t_smile + 0.5f * f->smile_boost, -1, 1);
    t_mouth = fmaxf(t_mouth, f->mouth_boost);
    t_eye = fminf(t_eye, 1.0f - f->eye_squint * 0.75f);
    if (f->talking) {
        f->talk_t += dt;
        float m = 0.25f + 0.45f * fabsf(sinf(f->talk_t * 11.0f)) * (0.6f + 0.4f * sinf(f->talk_t * 3.1f));
        t_mouth = fmaxf(t_mouth, m);
    }
    f->brow_l += (t_brow - f->brow_l) * k;
    f->brow_r += ((e->name && f->emo == EMO_SMUG ? 0.5f : t_brow) - f->brow_r) * k;
    f->brow_tilt += (t_tilt - f->brow_tilt) * k;
    f->smile += (t_smile - f->smile) * k;
    f->mouth_open += (t_mouth - f->mouth_open) * fminf(1.0f, dt * 18.0f);
    f->blush += (t_blush - f->blush) * k;
    f->eye_open += (t_eye - f->eye_open) * k;
    f->hearts += (e->hearts - f->hearts) * k;
    f->wink = e->wink;

    /* blinking */
    f->blink_t += dt;
    float blink = 0;
    if (f->blink_t > f->next_blink) {
        float u = (f->blink_t - f->next_blink) / 0.16f;
        if (u >= 1.0f) { f->blink_t = 0; f->next_blink = 1.8f + frand() * 4.5f; if (frand() < 0.15f) f->next_blink = 0.25f; }
        else blink = sinf(u * (float)M_PI);
    }
    f->eye_cur = f->eye_open * (1.0f - blink);

    /* gaze */
    vec2 g = v2(0, 0);
    bool look = f->look_valid || mouse_valid;
    vec2 tgt = f->look_valid ? f->look_target : mouse;
    if (look) {
        vec2 d = v2sub(tgt, f->sk.head);
        float dist = v2len(d);
        if (dist > 1.0f) {
            float m = clampf(dist / (120.0f * f->scale), 0.0f, 1.0f);
            g = v2(d.x / dist * m, d.y / dist * m);
        }
    }
    float gk = fminf(1.0f, dt * 12.0f);
    f->gaze.x += (g.x - f->gaze.x) * gk;
    f->gaze.y += (g.y - f->gaze.y) * gk;
}

void figure_update(figure *f, float dt, bool mouse_valid, vec2 mouse)
{
    dt = clampf(dt, 0.0f, 0.05f);
    f->idle_t += dt;

    /* reset per-frame animation side channels */
    f->smile_boost = f->mouth_boost = f->eye_squint = f->surprise_boost = 0;
    f->face_shake = 0;
    f->face_force = false;
    f->lift = 0;
    if (f->react_t > 0) f->react_t -= dt;

    /* facing */
    float ft = f->face_target;
    f->face += clampf(ft - f->face, -dt * 7.0f, dt * 7.0f);

    /* walking */
    float walk_goal = 0;
    if (f->walking) {
        float dx = f->walk_target - f->x;
        if (fabsf(dx) < 3.0f || f->mode != FM_FREE) { f->walking = false; }
        else {
            figure_face_dir(f, dx > 0 ? 1 : -1);
            float step = f->walk_speed * dt;
            if (fabsf(dx) < step) step = fabsf(dx);
            /* only move once mostly turned around */
            if (fabsf(f->face - f->face_target) < 0.5f) {
                f->x += (dx > 0 ? 1.0f : -1.0f) * step;
                f->walk_phase += step / (f->scale * (f->running ? 34.0f : 26.0f)) * (float)M_PI;
                walk_goal = 1;
            }
        }
    }
    f->walk_blend += (walk_goal - f->walk_blend) * fminf(1.0f, dt * 10.0f);
    if (f->walk_blend < 0.02f && !f->walking) f->walk_phase = 0;

    /* mirror flip with hysteresis (happens while facing the viewer) */
    if (f->dir > 0 && f->face < -0.15f) f->dir = -1;
    else if (f->dir < 0 && f->face > 0.15f) f->dir = 1;

    /* build target joints */
    float jt[J_COUNT];
    memcpy(jt, f->base.v, sizeof jt);

    /* idle motion: breathing + tiny sway */
    float br = sinf(f->idle_t * 2.1f);
    bool lying = figure_is_lying(f);
    jt[J_TORSO] += 0.012f * br;
    jt[J_HEAD] += 0.02f * sinf(f->idle_t * 0.9f + 1.0f);
    jt[J_SH0] += 0.012f * br; jt[J_SH1] -= 0.012f * br;
    if (!lying && f->walk_blend < 0.1f && f->mode == FM_FREE) jt[J_ROOT] += 0.01f * sinf(f->idle_t * 0.7f);

    if (f->walk_blend > 0.01f) apply_walk(f, jt, f->walk_blend);

    /* gaze affects head slightly */
    jt[J_HEAD] += 0.10f * f->gaze.x * (float)f->dir * 0.0f + 0.08f * f->gaze.y * -1.0f;

    if (f->anim_active) {
        f->anim_t += dt;
        apply_anim(f, jt, f->anim_t, f->anim_dur);
        if (f->anim_t >= f->anim_dur) {
            if (--f->anim_loops_left > 0) f->anim_t = 0;
            else { f->anim_active = false; }
        }
    }

    memcpy(f->jt, jt, sizeof jt);

    /* springs */
    const float kspring = 170.0f, cdamp = 2.0f * sqrtf(kspring) * 0.72f;
    int steps = 2;
    float h = dt / (float)steps;
    for (int s = 0; s < steps; s++) {
        for (int i = 0; i < J_COUNT; i++) {
            float a = kspring * (f->jt[i] - f->j[i]) - cdamp * f->jv[i];
            f->jv[i] += a * h;
            f->j[i] += f->jv[i] * h;
        }
    }

    if (f->face_force) { f->face = f->face_forced; }
    update_face(f, dt, mouse_valid, mouse);
    fig_update_skeleton(f, dt);
    fig_update_physics(f, dt);
}

/* ---------- hit testing ---------- */

static float dist_seg(vec2 p, vec2 a, vec2 b)
{
    vec2 ab = v2sub(b, a), ap = v2sub(p, a);
    float l2 = ab.x * ab.x + ab.y * ab.y;
    float t = l2 > 0 ? clampf((ap.x * ab.x + ap.y * ab.y) / l2, 0, 1) : 0;
    vec2 c = v2(a.x + ab.x * t, a.y + ab.y * t);
    return v2len(v2sub(p, c));
}

body_part figure_hit(const figure *f, float x, float y)
{
    const skeleton *k = &f->sk;
    float s = k->s;
    vec2 p = v2(x, y);
    if (v2len(v2sub(p, k->head)) < U_HEAD_R * 1.05f * s) return PART_HEAD;
    if (dist_seg(p, k->pelvis, k->chest) < 17.0f * s) return PART_BODY;
    for (int i = 0; i < 2; i++) {
        if (dist_seg(p, k->shoulder[i], k->elbow[i]) < 8.0f * s || dist_seg(p, k->elbow[i], k->hand[i]) < 8.0f * s) return PART_ARM;
        if (dist_seg(p, k->hip[i], k->knee[i]) < 10.0f * s || dist_seg(p, k->knee[i], k->ankle[i]) < 9.0f * s ||
            dist_seg(p, k->ankle[i], k->toe[i]) < 8.0f * s) return PART_LEG;
    }
    return PART_NONE;
}

static void rect_add(irect *out, int *n, int max, float x0, float y0, float x1, float y1, float pad)
{
    if (*n >= max) return;
    if (x0 > x1) { float t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { float t = y0; y0 = y1; y1 = t; }
    out[*n].x = (int)floorf(x0 - pad);
    out[*n].y = (int)floorf(y0 - pad);
    out[*n].w = (int)ceilf(x1 - x0 + 2 * pad);
    out[*n].h = (int)ceilf(y1 - y0 + 2 * pad);
    (*n)++;
}

int figure_input_rects(const figure *f, irect *out, int max)
{
    const skeleton *k = &f->sk;
    float s = k->s;
    int n = 0;
    rect_add(out, &n, max, k->head.x, k->head.y, k->head.x, k->head.y, U_HEAD_R * 1.1f * s);
    rect_add(out, &n, max, k->pelvis.x, k->pelvis.y, k->chest.x, k->chest.y, 17.0f * s);
    for (int i = 0; i < 2; i++) {
        rect_add(out, &n, max, k->shoulder[i].x, k->shoulder[i].y, k->elbow[i].x, k->elbow[i].y, 8.0f * s);
        rect_add(out, &n, max, k->elbow[i].x, k->elbow[i].y, k->hand[i].x, k->hand[i].y, 8.0f * s);
        rect_add(out, &n, max, k->hip[i].x, k->hip[i].y, k->knee[i].x, k->knee[i].y, 10.0f * s);
        rect_add(out, &n, max, k->knee[i].x, k->knee[i].y, k->ankle[i].x, k->ankle[i].y, 9.0f * s);
        rect_add(out, &n, max, k->ankle[i].x, k->ankle[i].y, k->toe[i].x, k->toe[i].y, 8.0f * s);
    }
    return n;
}

void figure_bounds(const figure *f, float *x0, float *y0, float *x1, float *y1)
{
    irect r[24];
    int n = figure_input_rects(f, r, 24);
    float ax = 1e9f, ay = 1e9f, bx = -1e9f, by = -1e9f;
    for (int i = 0; i < n; i++) {
        ax = fminf(ax, (float)r[i].x); ay = fminf(ay, (float)r[i].y);
        bx = fmaxf(bx, (float)(r[i].x + r[i].w)); by = fmaxf(by, (float)(r[i].y + r[i].h));
    }
    /* extra room for hair, tails, scarf */
    float m = 60.0f * f->scale;
    *x0 = ax - m; *y0 = ay - m * 0.6f; *x1 = bx + m; *y1 = by + 6;
}
