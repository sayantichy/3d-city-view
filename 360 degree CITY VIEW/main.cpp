// main.cpp
// Daily City Life 3D Scene (FreeGLUT, Fixed-Function, Immediate Mode)
// Target: Windows (MinGW/CodeBlocks)
// Link with: -lfreeglut -lopengl32 -lglu32 -lgdi32
//
// Keyboard Controls:
//   Arrow Left/Right : Camera Yaw (360°)
//   Arrow Up/Down    : Camera Pitch (clamped)
//   [  and  ]        : Zoom in / out
//   1..5             : Set Mode (1=Morning, 2=Noon, 3=Afternoon, 4=Evening, 5=Night)
//   M                : Cycle Modes
//   P                : Pause/Resume animation
//
// Modes:
//   1. Morning   — sunrise, warm light, school assembly, pickup stop
//   2. Noon      — harsh light, traffic jams that clear, umbrellas, bell stub,
//                  silhouettes inside school via translucent windows
//   3. Afternoon — soft light, food stalls & crowds, reduced traffic, long shadows,
//                  school dismissal + crosswalk density
//   4. Evening   — sunset gradient sky, stars, building/mall/restaurant lights on,
//                  calmer traffic, light fog, moon faintly visible
//   5. Night     — moon & stars, street lamps + vehicle headlights ON, fewer peds,
//                  stronger fog, shinier wet-looking road

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <algorithm>
#include <cstdint>   // for uint32_t

#ifdef _WIN32
#include <windows.h>
#endif

#include <GL/freeglut.h> // or <GL/glut.h>
static float g_noonJamPhase = 0.0f;
static const float PI = 3.14159265358979323846f;
static inline float deg2rad(float d) { return d * PI / 180.0f; }
static inline float clampf(float v, float a, float b) { return (v < a) ? a : (v > b ? b : v); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float smoothstep(float a, float b, float x)
{
    float t = clampf((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// -------------------------- Scene State --------------------------
struct Vehicle
{
    float x, z;      // Position on the road plane (y is fixed)
    float speed;     // Units per second
    int type;        // 0=car,1=bus,2=van
    float waitTimer; // >0 when stopped at pickup (morning)
};

struct Pedestrian
{
    float x, z; // Sidewalk path
    float speed;
    int side; // 0=left sidewalk, 1=right sidewalk
};

enum TrafficState
{
    Flow = 0,
    Build,
    Hold,
    Clear
};

struct SceneState
{
    int currentMode; // 1..5
    bool paused;

    // Camera (orbit around origin)
    float camYaw;       // degrees
    float camPitch;     // degrees (clamped)
    float camDist;      // distance to target
    float camTarget[3]; // look-at target

    // Lighting scaffold (modifiable per mode)
    float ambient[4];
    float diffuse[4];
    float specular[4];
    float lightPos[4]; // positional light (w=1)

    // Fog scaffold
    float fogDensity; // 0 = off, >0 on

    // Animation
    float timeSec; // accumulated time (seconds)

    // Morning sun (angle from horizon)
    float sunAngleDeg;  // 0..55 during sunrise
    float sunrisePhase; // 0..1 normalized

    // Noon traffic jam controller
    TrafficState trafficState;
    float trafficTimer; // seconds in current state
    bool noonBellRang;

    // Afternoon timing for dismissal / stalls
    float afternoonTimer; // runs in mode 3

    // Evening hooks
    float eveningSkyT; // 0..1 sunset blend (animated in mode 4)
    bool lightsOn;     // building/street lights (street lamps used at 5)

    // Traffic & pedestrians
    static const int kNumVehicles = 12;
    static const int kNumPedestrians = 16;
    Vehicle vehicles[kNumVehicles];
    Pedestrian peds[kNumPedestrians];
    bool extraLightsOn; // toggle extra GL lights (street/intersection + rooftop)
    bool orbitCam;      // auto orbit camera
    float orbitSpeed;
} g;

// -------------------------- Forward Decls --------------------------
void initGL();
void resetScene();
void applyLightingForMode();
void updateScene(float dt);
void display();
void reshape(int w, int h);
void timerCB(int value);
void specialKeyCB(int key, int x, int y);
void keyCB(unsigned char key, int x, int y);

// Draw helpers
void drawUnitBox(float sx, float sy, float sz);
void drawCylinderY(float r, float h, int slices); // Y-up cylinder
void drawSphere(float r, int slices, int stacks);

// Drawers
void drawScene();
void drawSky();
void drawSun();
void drawMoonAndStars(); // Night & faint at Evening
void drawRoad();
void drawRoadDividers();
void drawSidewalks();
void drawCurbs();
void drawStreetShoulders();
void drawCrosswalk(); // Afternoon
void drawGarden();
void drawBuildings();
void drawHills();
void drawStreetLamps(); // lamps glow at Night
void drawTrees();
void drawCars();
void drawCarModel(int type);
void drawPedestrians();
void drawPerson(float phase);
void drawPedShadow(float x, float z, float r = 0.35f);
void drawCarShadow(float x, float z, float scaleZ = 1.6f);
void drawUmbrella();            // Noon pedestrians
void drawTrafficLights();       // implemented
void drawSchool();              // morning/noon/afternoon
void drawMallsAndRestaurants(); // Evening glow + remains at Night
void drawFoodStalls();          // Afternoon
void drawAfternoonDismissal();  // Afternoon
void drawStars();               // Evening + Night
// Flyover/overpass extras
void drawFlyoverTraffic();      // cars that travel along the elevated flyover
void drawOverpassPedestrians(); // people walking across the straight overpass

// Night helpers
void enableBuildingWindowEmissive(bool on);
void drawHeadlightsForCar(const Vehicle &v);
void drawLaneLines();
void drawZebraCrossing();   // example crossing before origin
void drawZebraCrossing();
// Noon helpers
void triggerSchoolBell();
float trafficSpeedScaleNoon();
void drawRooftopBillboard(float panelW, float panelH, float glowPhase);
void drawWallLamp(bool on);
void drawRotatingBeacon(float radius, float pulseT);

// -------------------------- Initialization --------------------------
void initGL()
{
    glutSetOption(GLUT_ACTION_ON_WINDOW_CLOSE, GLUT_ACTION_GLUTMAINLOOP_RETURNS);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glShadeModel(GL_SMOOTH);

    // Let glColor affect material
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);

    // Specular enabled globally; tuned per-material with shininess
    GLfloat whiteSpec[4] = {0.25f, 0.25f, 0.25f, 1.0f};
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, whiteSpec);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 20.0f);
    // Slightly brighter global ambient and separate specular
    // Slightly brighter global ambient; separate specular only if supported
    GLfloat globalAmb[4] = {0.15f, 0.15f, 0.17f, 1.f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, globalAmb);
    #ifdef GL_LIGHT_MODEL_COLOR_CONTROL
    #ifdef GL_SEPARATE_SPECULAR_COLOR
        glLightModeli(GL_LIGHT_MODEL_COLOR_CONTROL, GL_SEPARATE_SPECULAR_COLOR);
    #endif
    #endif

    // Fog scaffold
    glFogi(GL_FOG_MODE, GL_EXP2);
    GLfloat fogColor[4] = {0.68f, 0.78f, 0.92f, 1.0f};
    glFogfv(GL_FOG_COLOR, fogColor);
    glFogf(GL_FOG_DENSITY, 0.0f);
    glClearColor(fogColor[0], fogColor[1], fogColor[2], fogColor[3]);

    // Blending for soft blob shadows & translucent windows/umbrellas/glows
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void resetScene()
{
    g.currentMode = 1;
    g.paused = false;

    g.camYaw = 30.0f;
    g.camPitch = 18.0f;
    g.camDist = 55.0f;
    g.camTarget[0] = 0.0f;
    g.camTarget[1] = 1.5f;
    g.camTarget[2] = 0.0f;

    g.ambient[0] = 0.35f;
    g.ambient[1] = 0.35f;
    g.ambient[2] = 0.40f;
    g.ambient[3] = 1.0f;
    g.diffuse[0] = 0.9f;
    g.diffuse[1] = 0.9f;
    g.diffuse[2] = 0.9f;
    g.diffuse[3] = 1.0f;
    g.specular[0] = 0.25f;
    g.specular[1] = 0.25f;
    g.specular[2] = 0.25f;
    g.specular[3] = 1.0f;
    g.lightPos[0] = 60.0f;
    g.lightPos[1] = 100.0f;
    g.lightPos[2] = 50.0f;
    g.lightPos[3] = 1.0f;

    g.fogDensity = 0.0f;
    g.timeSec = 0.0f;

    // Morning sun initial state
    g.sunAngleDeg = 5.0f; // just at/above horizon
    g.sunrisePhase = 0.0f;

    // Noon traffic state
    g.trafficState = Flow;
    g.trafficTimer = 0.0f;
    g.noonBellRang = false;

    // Afternoon
    g.afternoonTimer = 0.0f;

    // Evening
    g.eveningSkyT = 0.0f;
    g.lightsOn = false;

    g.extraLightsOn = true;
    g.orbitCam = false;
    g.orbitSpeed = 12.0f; // deg/sec
                          // === Flyover parametric path & frame (global helpers) ===
                          // Path centerline for the flyover (t in [0,1])

    // Vehicles (four lanes along Z)
    const float lanes[4] = {-5.25f, -1.75f, 1.75f, 5.25f};
    for (int i = 0; i < SceneState::kNumVehicles; ++i)
    {
        g.vehicles[i].x = lanes[i % 4];
        g.vehicles[i].z = -120.0f - i * 15.0f;
        g.vehicles[i].speed = 7.5f + (i % 5) * 1.2f; // 7.5..12.3
        g.vehicles[i].type = i % 6;
        g.vehicles[i].waitTimer = 0.0f;
    }

    // Pedestrians on sidewalks (left = x=-11.5, right = x=+11.5)
    for (int i = 0; i < SceneState::kNumPedestrians; ++i)
    {
        g.peds[i].side = (i % 2);
        g.peds[i].x = g.peds[i].side ? +11.5f : -11.5f;
        g.peds[i].z = (i * 7.0f) - 40.0f;
        g.peds[i].speed = 1.6f + (i % 3) * 0.4f; // 1.6..2.4
    }
}
static inline void flyoverPath(float t, float &x, float &y, float &z)
{
    const float H = 3.8f; // base height used in road code
    float z0 = -110.0f, z1 = 110.0f;
    z = z0 + (z1 - z0) * t;
    x = -14.0f + 22.0f * std::sin(t * PI * 0.85f) + 5.0f * std::sin(t * PI * 2.0f);
    y = H + 0.7f * std::sin(t * PI);
}

// Build a small Frenet-ish frame in XZ (forward tangent & left normal)
static inline void flyoverFrameXZ(float t, float &x, float &y, float &z,
                                  float &tx, float &tz, float &nx, float &nz)
{
    const int SEG = 40;
    float x2, y2, z2;
    float t2 = std::min(1.0f, t + 1.0f / SEG);
    flyoverPath(t, x, y, z);
    flyoverPath(t2, x2, y2, z2);
    tx = x2 - x;
    tz = z2 - z;
    float len = std::max(0.0001f, std::sqrt(tx * tx + tz * tz));
    tx /= len;
    tz /= len;
    nx = -tz;
    nz = tx; // left normal
}
void drawFlyoverTraffic()
{
    const int N = 8;            // number of cars total on the flyover
    const float W = 5.2f;       // flyover width (match road code)
    const float laneOff = 0.9f; // half-lane offset from center (each side)
    const float carH = 0.6f;    // car center height above deck (same as ground)

    // Small helper: soft shadow blob on the DECK at (x,y,z)
    auto deckShadow = [](float x, float y, float z, float rx, float rz, float a)
    {
        glDisable(GL_LIGHTING);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glColor4f(0.0f, 0.0f, 0.0f, a);
        glBegin(GL_TRIANGLE_FAN);
        glVertex3f(x, y + 0.001f, z);
        for (int i = 0; i <= 24; ++i)
        {
            float th = i * (2.0f * PI / 24.0f);
            glVertex3f(x + std::cos(th) * rx, y + 0.001f, z + std::sin(th) * rz);
        }
        glEnd();
        glDisable(GL_BLEND);
        glEnable(GL_LIGHTING);
    };

    for (int i = 0; i < N; ++i)
    {
        // Param progression along the flyover (wrap)
        float speed = 0.06f + 0.02f * ((i % 3)); // 0.06..0.10 in t/sec
        float t = std::fmod(g.timeSec * speed + (i / (float)N), 1.0f);
        float x, y, z, tx, tz, nx, nz;
        flyoverFrameXZ(t, x, y, z, tx, tz, nx, nz);

        // Choose lane: alternate left/right of center
        float side = (i % 2 == 0) ? +1.0f : -1.0f;
        float halfW = W * 0.5f;
        float laneX = x + nx * side * laneOff;
        float laneZ = z + nz * side * laneOff;
        float laneY = y; // deck height at centerline (banking small, we can ignore or add)
        // Optional light banking: small tilt effect (purely visual)
        float bank = 0.10f * std::sin(t * PI * 1.2f);
        laneY += (side > 0 ? +bank : -bank);

        // Shadow on deck
        deckShadow(laneX, laneY, laneZ, 1.2f, 1.8f, 0.22f);

        // Draw the car
        glPushMatrix();
        glTranslatef(laneX, laneY + carH, laneZ);
        // Orient car so it faces the tangent (+Z-ish along tx,tz)
        float yawDeg = std::atan2(tx, tz) * 180.0f / PI;
        glRotatef(yawDeg, 0, 1, 0);
        // Type based on i
        int type = i % 6; // reuse your 0/1/2
        drawCarModel(type);
        glPopMatrix();

        // Simple headlights at Night on the flyover
        if (g.currentMode == 5)
        {
            // two bulbs in front of the car
            float frontDist = (type == 1) ? 3.0f : (type == 2 ? 2.2f : 1.8f);
            float hw = (type == 1) ? 0.7f : 0.55f;
            float bx = laneX + tx * frontDist;
            float bz = laneZ + tz * frontDist;
            float by = laneY + carH * 0.9f;

            auto bulb = [&](float sideMul)
            {
                glDisable(GL_LIGHTING);
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                glColor4f(1.0f, 1.0f, 0.95f, 0.75f);
                glBegin(GL_TRIANGLE_FAN);
                glVertex3f(bx + nx * hw * sideMul, by, bz + nz * hw * sideMul);
                for (int k = 0; k <= 24; ++k)
                {
                    float a = k * (2.0f * PI / 24.0f);
                    glVertex3f(bx + nx * hw * sideMul + std::cos(a) * 0.22f,
                               by,
                               bz + nz * hw * sideMul + std::sin(a) * 0.22f);
                }
                glEnd();
                // forward beam on deck
                glBegin(GL_TRIANGLE_STRIP);
                int seg = 10;
                float L = (type == 1) ? 16.0f : 12.0f;
                for (int s = 0; s <= seg; ++s)
                {
                    float tt = s / (float)seg;
                    float fx = bx + nx * hw * sideMul + tx * tt * L;
                    float fz = bz + nz * hw * sideMul + tz * tt * L;
                    float alpha = (1.0f - tt) * 0.22f;
                    glColor4f(1.0f, 1.0f, 0.95f, alpha);
                    glVertex3f(fx - nx * 0.35f, laneY + 0.02f, fz - nz * 0.28f);
                    glVertex3f(fx + nx * 0.35f, laneY + 0.02f, fz + nz * 0.28f);
                }
                glEnd();
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glDisable(GL_BLEND);
                glEnable(GL_LIGHTING);
            };
            bulb(-1.0f);
            bulb(+1.0f);
        }
    }
}
void drawOverpassPedestrians()
{
    const float yDeck = 3.6f;
    const float halfLen = 24.0f;
    const float halfW = 2.6f;
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);

    // Walkway offsets slightly inside the guardrails
    const float zNear = halfW - 0.35f; // north side ( +Z )
    const float zFar = -halfW + 0.35f; // south side ( -Z )

    // Shadow on deck at arbitrary Y (flattened ellipse)
    auto deckShadow = [](float x, float y, float z, float r)
    {
        glDisable(GL_LIGHTING);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glColor4f(0.0f, 0.0f, 0.0f, 0.22f);
        glBegin(GL_TRIANGLE_FAN);
        glVertex3f(x, y + 0.001f, z);
        for (int i = 0; i <= 18; ++i)
        {
            float a = i * (2.0f * PI / 18.0f);
            glVertex3f(x + std::cos(a) * r, y + 0.001f, z + std::sin(a) * r * 0.75f);
        }
        glEnd();
        glDisable(GL_BLEND);
        glEnable(GL_LIGHTING);
    };

    // People counts per side
    const int Nside = 8;

    // +X direction on the north side (zNear)
    for (int i = 0; i < Nside; ++i)
    {
        float speed = 1.0f + 0.25f * ((i % 3)); // 1.0..1.5 units/sec
        float loop = 2.0f * halfLen;            // total loop distance
        float x = -halfLen + std::fmod(g.timeSec * speed + i * 2.5f, loop);
        float z = zNear;

        deckShadow(x, yDeck, z, 0.35f);
        glPushMatrix();
        glTranslatef(x, 0.9f + yDeck, z);
        // face along +X
        glRotatef(90.0f, 0, 1, 0);
        drawPerson(g.timeSec * 1.2f + i * 0.8f);
        glPopMatrix();
    }

    // -X direction on the south side (zFar)
    for (int i = 0; i < Nside; ++i)
    {
        float speed = 1.0f + 0.20f * ((i % 4));
        float loop = 2.0f * halfLen;
        float x = halfLen - std::fmod(g.timeSec * speed + i * 2.1f, loop);
        float z = zFar;

        deckShadow(x, yDeck, z, 0.35f);
        glPushMatrix();
        glTranslatef(x, 0.9f + yDeck, z);
        // face along -X
        glRotatef(-90.0f, 0, 1, 0);
        drawPerson(g.timeSec * 3.0f + i * 0.7f);
        glPopMatrix();
    }
}

// -------------------------- Lighting & Fog --------------------------
void applyLightingForMode()
{
     glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);

    // Ambient model: brighter by day, darker at night

    const GLfloat nightAmbient[4] = {0.05f, 0.05f, 0.07f, 1.0f};

    // Key light (diffuse) — default values, then tweaked per mode
    GLfloat diffuse[4] = {0.90f, 0.90f, 0.90f, 1.0f};
    float amb[4], dif[4], spc[4], lightPos[4];
    for (int i = 0; i < 4; ++i)
    {
        amb[i] = g.ambient[i];
        dif[i] = g.diffuse[i];
        spc[i] = g.specular[i];
        lightPos[i] = g.lightPos[i];
    }

    // default: lights off, will enable in 4/5
    g.lightsOn = false;

    switch (g.currentMode)
    {
    case 1:
    {                             // Morning — off‑white ambient, warm sun still OK
        float t = g.sunrisePhase; // 0..1

        // Off‑white ambient (nearly neutral, tiny warmth)
        amb[0] = lerpf(0.36f, 0.56f, t);
        amb[1] = lerpf(0.36f, 0.56f, t);
        amb[2] = lerpf(0.34f, 0.53f, t);
        amb[3] = 1.0f;

        // Keep your existing (slightly warm) diffuse if you like the sunrise feel
        dif[0] = lerpf(0.85f, 0.95f, t);
        dif[1] = lerpf(0.70f, 0.88f, t);
        dif[2] = lerpf(0.55f, 0.80f, t);
        dif[3] = 1.0f;

        g.fogDensity = 0.006f * (1.0f - t * 0.6f);

        float elev = deg2rad(lerpf(5.0f, 45.0f, t));
        float azim = deg2rad(lerpf(-30.0f, 20.0f, t));
        float R = 120.0f;
        lightPos[0] = R * std::cos(elev) * std::cos(azim);
        lightPos[2] = R * std::cos(elev) * std::sin(azim);
        lightPos[1] = R * std::sin(elev);
        lightPos[3] = 1.0f;
        break;
    }

    case 2:
    { // Noon — harsh light, no fog
        amb[0] = 0.32f;
        amb[1] = 0.32f;
        amb[2] = 0.32f;
        amb[3] = 1.0f;
        dif[0] = 1.00f;
        dif[1] = 1.00f;
        dif[2] = 0.98f;
        dif[3] = 1.0f;
        g.fogDensity = 0.0f;
        float elev = deg2rad(70.0f);
        float azim = deg2rad(0.0f);
        float R = 140.0f;
        lightPos[0] = R * std::cos(elev) * std::cos(azim);
        lightPos[2] = R * std::cos(elev) * std::sin(azim);
        lightPos[1] = R * std::sin(elev);
        lightPos[3] = 1.0f;
        break;
    }
    case 3:
    { // Afternoon — softer light, a bit hazy
        amb[0] = 0.38f;
        amb[1] = 0.36f;
        amb[2] = 0.34f;
        amb[3] = 1.0f;
        dif[0] = 0.92f;
        dif[1] = 0.86f;
        dif[2] = 0.80f;
        dif[3] = 1.0f;
        g.fogDensity = 0.0045f;

        float elev = deg2rad(40.0f);
        float azim = deg2rad(25.0f);
        float R = 130.0f;
        lightPos[0] = R * std::cos(elev) * std::cos(azim);
        lightPos[2] = R * std::cos(elev) * std::sin(azim);
        lightPos[1] = R * std::sin(elev);
        lightPos[3] = 1.0f;
        break;
    }
    case 4:
    { // Evening — cool ambient, warmer sun, light fog; lights on
        g.lightsOn = true;
        amb[0] = 0.22f;
        amb[1] = 0.24f;
        amb[2] = 0.30f;
        amb[3] = 1.0f;
        dif[0] = 0.78f;
        dif[1] = 0.62f;
        dif[2] = 0.50f;
        dif[3] = 1.0f;
        g.fogDensity = 0.012f;

        float elev = deg2rad(20.0f);
        float azim = deg2rad(30.0f);
        float R = 120.0f;
        lightPos[0] = R * std::cos(elev) * std::cos(azim);
        lightPos[2] = R * std::cos(elev) * std::sin(azim);
        lightPos[1] = R * std::sin(elev);
        lightPos[3] = 1.0f;
        break;
    }
    case 5:
    { // Night

    diffuse[0]=0.22f; diffuse[1]=0.26f; diffuse[2]=0.34f;
    glLightfv(GL_LIGHT0, GL_DIFFUSE, diffuse);
    g.fogDensity = 0.025f;
    // Global ambient darker
    { GLfloat gAmb[4]={0.05f,0.05f,0.07f,1}; glLightModelfv(GL_LIGHT_MODEL_AMBIENT, gAmb); }
    // Slightly denser fog
    /*glEnable(GL_FOG);
    { GLfloat fogColor[4]={0.85f,0.85f,0.85f,1};
      glFogfv(GL_FOG_COLOR,fogColor); glFogi(GL_FOG_MODE,GL_EXP2); glFogf(GL_FOG_DENSITY,0.035f);}*/
    break;


    }
    }

    glLightfv(GL_LIGHT0, GL_POSITION, lightPos);
    glLightfv(GL_LIGHT0, GL_AMBIENT, amb);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, dif);
    glLightfv(GL_LIGHT0, GL_SPECULAR, spc);
    // ---------------- Extra Lights ----------------
    // GL_LIGHT1: warm intersection light around z≈0 (boost at evening/night)
    if (g.extraLightsOn)
    {
        GLfloat amb1[4] = {0, 0, 0, 1};
        float k1 = (g.currentMode >= 4) ? 1.0f : 0.55f;
        GLfloat dif1[4] = {1.0f * k1, 0.90f * k1, 0.70f * k1, 1.0f};
        GLfloat spc1[4] = {0.15f * k1, 0.15f * k1, 0.15f * k1, 1.0f};
        GLfloat pos1[4] = {0.0f, 6.0f, 0.0f, 1.0f}; // center intersection

        glEnable(GL_LIGHT1);
        glLightfv(GL_LIGHT1, GL_AMBIENT, amb1);
        glLightfv(GL_LIGHT1, GL_DIFFUSE, dif1);
        glLightfv(GL_LIGHT1, GL_SPECULAR, spc1);
        glLightfv(GL_LIGHT1, GL_POSITION, pos1);
        glLightf(GL_LIGHT1, GL_CONSTANT_ATTENUATION, 0.7f);
        glLightf(GL_LIGHT1, GL_LINEAR_ATTENUATION, 0.03f);
        glLightf(GL_LIGHT1, GL_QUADRATIC_ATTENUATION, 0.007f);
    }
    else
    {
        glDisable(GL_LIGHT1);
    }

    // GL_LIGHT2: cool rooftop light over right-side blocks
    if (g.extraLightsOn)
    {
        GLfloat amb2[4] = {0, 0, 0, 1};
        float k2 = (g.currentMode >= 4) ? 1.0f : 0.45f;
        GLfloat dif2[4] = {0.60f * k2, 0.80f * k2, 1.00f * k2, 1.0f};
        GLfloat spc2[4] = {0.12f * k2, 0.12f * k2, 0.16f * k2, 1.0f};
        GLfloat pos2[4] = {16.0f, 10.0f, 20.0f, 1.0f}; // above the right row

        glEnable(GL_LIGHT2);
        glLightfv(GL_LIGHT2, GL_AMBIENT, amb2);
        glLightfv(GL_LIGHT2, GL_DIFFUSE, dif2);
        glLightfv(GL_LIGHT2, GL_SPECULAR, spc2);
        glLightfv(GL_LIGHT2, GL_POSITION, pos2);
        glLightf(GL_LIGHT2, GL_CONSTANT_ATTENUATION, 0.8f);
        glLightf(GL_LIGHT2, GL_LINEAR_ATTENUATION, 0.025f);
        glLightf(GL_LIGHT2, GL_QUADRATIC_ATTENUATION, 0.006f);
    }
    else
    {
        glDisable(GL_LIGHT2);
    }

    if (g.fogDensity > 0.0f)
    {
        glEnable(GL_FOG);
        glFogf(GL_FOG_DENSITY, g.fogDensity);
    }
    else
    {
        glDisable(GL_FOG);
        glFogf(GL_FOG_DENSITY, 0.0f);
    }
}

// -------------------------- Noon helpers --------------------------
void triggerSchoolBell()
{
    if (!g.noonBellRang)
    {
        std::printf("[Noon] School bell rang!\n");
        g.noonBellRang = true;
    }
}

float trafficSpeedScaleNoon()
{
    switch (g.trafficState)
    {
    case Flow:
        return 1.15f;
    case Build:
        return lerpf(1.0f, 0.15f, std::min(1.0f, g.trafficTimer / 6.0f));
    case Hold:
        return 0.02f;
    case Clear:
        return lerpf(0.2f, 1.0f, std::min(1.0f, g.trafficTimer / 4.0f));
    }
    return 1.0f;
}

// -------------------------- Update --------------------------
void updateScene(float dt)
{
    if (g.paused)
        return;

    g.timeSec += dt;
    if (g.orbitCam)
    {
        g.camYaw += g.orbitSpeed * dt;
        if (g.camYaw > 360.0f)
            g.camYaw -= 360.0f;
    }

    // Morning sunrise progression (loop gently)
    if (g.currentMode == 1)
    {
        g.sunrisePhase += dt * 0.02f; // slow rise
        if (g.sunrisePhase > 1.0f)
            g.sunrisePhase -= 1.0f;
    }

    // Noon traffic state machine
     if (g.currentMode == 2)
    {
        g.trafficTimer += dt;
        switch (g.trafficState)
        {
        case Flow:
            if (g.trafficTimer > 10.0f)
            {
                g.trafficState = Build;
                g.trafficTimer = 0.0f;
            }
            break;
        case Build:
            if (g.trafficTimer > 6.0f)
            {
                g.trafficState = Hold;
                g.trafficTimer = 0.0f;
            }
            break;
        case Hold:
            if (g.trafficTimer > 4.0f)
            {
                g.trafficState = Clear;
                g.trafficTimer = 0.0f;
            }
            break;
        case Clear:
            if (g.trafficTimer > 4.0f)
            {
                g.trafficState = Flow;
                g.trafficTimer = 0.0f;
            }
            break;
        }
    }
    else
    {
        g.trafficState = Flow;
        g.trafficTimer = 0.0f;
        if (g.currentMode != 2)
            g.noonBellRang = false;
    }


    // Afternoon timer
    if (g.currentMode == 3)
        g.afternoonTimer += dt;
    else
        g.afternoonTimer = 0.0f;

    // Evening sky transition
    if (g.currentMode == 4)
    {
        g.eveningSkyT += dt * 0.05f;
        if (g.eveningSkyT > 1.0f)
            g.eveningSkyT = 1.0f;
    }
    else
    {
        g.eveningSkyT = 0.0f;
    }

    // Vehicles movement
    float vehScale = 1.0f;
    if (g.currentMode == 2)
        vehScale = trafficSpeedScaleNoon();
    if (g.currentMode == 3)
        vehScale = 0.65f + 0.05f * std::sin(g.timeSec * 0.6f); // reduced traffic
    if (g.currentMode == 4)
        vehScale = 0.58f + 0.04f * std::sin(g.timeSec * 0.5f); // calmer evening
    if (g.currentMode == 5)
        vehScale = 0.45f + 0.03f * std::sin(g.timeSec * 0.4f); // slow night

    for (int i = 0; i < SceneState::kNumVehicles; ++i)
    {
        Vehicle &v = g.vehicles[i];
        if (g.currentMode == 1)
        {
            if (v.waitTimer > 0.0f)
                v.waitTimer -= dt;
            else
            {
                v.z += v.speed * dt;
                if (std::fabs(v.z - 5.0f) < 1.2f && std::fabs(v.x + 1.75f) < 0.1f)
                    v.waitTimer = 0.8f + (i % 3) * 0.6f;
            }
        }
        else
        {
            v.z += v.speed * dt * vehScale;
        }

        // Afternoon occasional slowdowns near food stalls
        if (g.currentMode == 3)
        {
            if (std::fabs(v.z + 30.0f) < 3.0f || std::fabs(v.z - 30.0f) < 3.0f)
                v.z += v.speed * dt * (-0.5f);
        }

        if (v.z > 140.0f)
            v.z = -140.0f;
    }

    // Pedestrians move along +/-Z depending on side
    for (int i = 0; i < SceneState::kNumPedestrians; ++i)
    {
        float dir = (g.peds[i].side == 0) ? +1.0f : -1.0f;
        float spd = g.peds[i].speed;

        // Afternoon: slow near crosswalk to accumulate density
        if (g.currentMode == 3 && std::fabs(g.peds[i].z) < 8.0f)
            spd *= 0.35f;
        // Night: slower walkers
        if (g.currentMode == 5)
            spd *= 0.6f;

        g.peds[i].z += dir * spd * dt;
        if (g.peds[i].z > 70.0f)
            g.peds[i].z = -70.0f;
        if (g.peds[i].z < -70.0f)
            g.peds[i].z = 70.0f;
    }
}

// -------------------------- Drawing Helpers --------------------------
void drawUnitBox(float sx, float sy, float sz)
{
    glPushMatrix();
    glScalef(sx, sy, sz);
    glutSolidCube(1.0);
    glPopMatrix();
}

// Cylinder that grows along +Y (so it's intuitive for poles/trunks)
void drawCylinderY(float r, float h, int slices)
{
    glPushMatrix();
    glRotatef(-90.0f, 1, 0, 0); // Z -> Y
    GLUquadric *q = gluNewQuadric();
    gluCylinder(q, r, r, h, slices, 1);
    // top cap
    glPushMatrix();
    glTranslatef(0, 0, h);
    gluDisk(q, 0, r, slices, 1);
    glPopMatrix();
    // bottom cap
    glRotatef(180, 1, 0, 0);
    gluDisk(q, 0, r, slices, 1);
    gluDeleteQuadric(q);
    glPopMatrix();
}

void drawSphere(float r, int slices, int stacks)
{
    glutSolidSphere(r, slices, stacks);
}
static inline void getCameraPos2(float &cx, float &cy, float &cz)
{
    float yawRad = deg2rad(g.camYaw);
    float pitchRad = deg2rad(g.camPitch);
    cx = g.camTarget[0] + g.camDist * std::cos(pitchRad) * std::cos(yawRad);
    cy = g.camTarget[1] + g.camDist * std::sin(pitchRad);
    cz = g.camTarget[2] + g.camDist * std::cos(pitchRad) * std::sin(yawRad);
}
// --- Helpers for clouds and birds ---
static void drawCloud(float x, float y, float z, float scale = 1.0f)
{
    glPushMatrix();
    glTranslatef(x, y, z);
    glScalef(scale, scale * 0.8f, scale * 1.0f); // squash a bit in Y (flatter clouds)

    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Subtle time-of-day tint
    float r=1.0f, gC=1.0f, b=1.0f, a=0.65f;
    if (g.currentMode == 1) { r=1.0f; gC=0.95f; b=0.85f; } // morning warm
    if (g.currentMode == 3) { r=0.95f; gC=0.95f; b=0.95f; } // afternoon neutral
    if (g.currentMode >= 4){ r=0.8f;  gC=0.85f; b=0.95f; a=0.55f; } // evening/night bluish

    glColor4f(r,gC,b,a);

    // Small “breeze wiggle”
    float t = g.timeSec * 0.25f;
    float wig = 0.25f * std::sin(t + x*0.2f + z*0.15f);

    // Main puff cluster
    glutSolidSphere(2.2f + wig*0.1f, 16, 12);
    glPushMatrix(); glTranslatef(-2.0f, 0.4f+wig*0.1f, 0.0f); glutSolidSphere(1.5f, 14, 10); glPopMatrix();
    glPushMatrix(); glTranslatef( 2.2f, 0.3f-wig*0.1f, 0.0f); glutSolidSphere(1.7f, 14, 10); glPopMatrix();
    glPushMatrix(); glTranslatef( 0.0f, 1.0f,  0.9f);       glutSolidSphere(1.1f, 12, 8);  glPopMatrix();
    glPushMatrix(); glTranslatef(-1.2f, 0.6f,  0.8f);       glutSolidSphere(1.0f, 12, 8);  glPopMatrix();
    glPushMatrix(); glTranslatef( 1.4f, 0.5f, -0.6f);       glutSolidSphere(1.0f, 12, 8);  glPopMatrix();

    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
    glPopMatrix();
}
// Renders a sky full of clouds
// ---------------- Cloud System: parallax, scrolling, wrap ----------------
struct CloudSeed {
    float x0, y, z;   // base position
    float scale;      // size
    float speed;      // base drift speed (+X)
};

static std::vector<CloudSeed> g_cloudNear;   // large, close, faster
static std::vector<CloudSeed> g_cloudMid;    // medium
static std::vector<CloudSeed> g_cloudFar;    // small, far, slower
static bool g_cloudsInit = false;

// Simple deterministic RNG (so placement is stable across runs)
static uint32_t rngState = 1234567u;
static inline float frand(float a, float b){
    rngState = 1664525u * rngState + 1013904223u;
    float u = (rngState >> 8) * (1.0f/16777216.0f); // 0..1
    return a + (b-a)*u;
}

// Call once at startup (or lazy inside draw)
static void initCloudsSky()
{
    if (g_cloudsInit) return;
    g_cloudsInit = true;

    auto fillLayer = [&](std::vector<CloudSeed>& layer,
                         int count, float xMin, float xMax,
                         float zMin, float zMax, float yMin, float yMax,
                         float sMin, float sMax, float vMin, float vMax)
    {
        layer.reserve(count);
        for (int i=0;i<count;i++){
            CloudSeed c;
            c.x0    = frand(xMin, xMax);
            c.z     = frand(zMin, zMax);
            c.y     = frand(yMin, yMax);
            c.scale = frand(sMin, sMax);
            c.speed = frand(vMin, vMax);
            layer.push_back(c);
        }
    };

    // Tweak spans to match your world (XZ roughly -160..160)
    fillLayer(g_cloudNear,  24, -220.f, 220.f, -140.f,  60.f,  18.f, 26.f, 1.2f, 1.9f, 0.60f, 0.90f);
    fillLayer(g_cloudMid,   36, -240.f, 240.f, -160.f, 120.f,  22.f, 30.f, 0.9f, 1.4f, 0.35f, 0.60f);
    fillLayer(g_cloudFar,   44, -260.f, 260.f, -180.f, 150.f,  26.f, 34.f, 0.6f, 1.0f, 0.18f, 0.35f);
}

// Draw all clouds with mode-aware wind and seamless wrap
static void drawCloudsSky()
{
    if (!g_cloudsInit) initCloudsSky();

    // Global wind scale by mode (feel free to tweak)
    float wind = 1.0f;
    switch (g.currentMode){
        case 1: wind = 0.9f;  break;  // Morning gentle
        case 2: wind = 0.7f;  break;  // Noon calmer
        case 3: wind = 1.1f;  break;  // Afternoon breezier
        case 4: wind = 0.8f;  break;  // Evening slow
        case 5: wind = 0.6f;  break;  // Night very slow
    }

    // Optional slight gusting over time
    wind *= 0.9f + 0.2f * std::sin(g.timeSec * 0.07f);

    // Render a layer helper: scroll + wrap on X
    auto drawLayer = [&](const std::vector<CloudSeed>& layer, float wrapHalfSpan)
    {
        const float span = wrapHalfSpan * 2.0f;
        for (const auto& c : layer){
            float drift = (c.speed * wind) * g.timeSec;        // +X drift
            float x = c.x0 + drift;

            // wrap: keep within [-wrapHalfSpan, +wrapHalfSpan]
            if (x >  wrapHalfSpan) x -= span * std::floor((x + wrapHalfSpan)/span);
            if (x < -wrapHalfSpan) x += span * std::floor((wrapHalfSpan - x)/span);

            drawCloud(x, c.y, c.z, c.scale);
        }
    };

    // Draw far → mid → near for nicer layering (depth test will also help)
    drawLayer(g_cloudFar,  260.f);
    drawLayer(g_cloudMid,  240.f);
    drawLayer(g_cloudNear, 220.f);
}



static void drawBird(float x, float y, float z, float scale = 1.0f, float t = 0.0f)
{
    glPushMatrix();
    glTranslatef(x, y, z);
    glScalef(scale, scale, scale);

    // wing flap & tiny bob
    float flap = 0.55f + 0.45f * std::sin(t * 7.0f);
    float wingLen = 0.65f;
    float lift = 0.10f * std::sin(t * 2.4f);

    glDisable(GL_LIGHTING);
    float shade = 0.10f + 0.08f * std::sin(t * 1.7f + x * 0.07f + z * 0.05f);
    glColor3f(shade, shade, shade);

    glBegin(GL_LINES);
        // body (tiny)
        glVertex3f(0.0f, lift, 0.0f);
        glVertex3f(0.0f, lift + 0.02f, 0.0f);

        // wings (simple V that opens/closes)
        glVertex3f(0.0f, lift, 0.0f);
        glVertex3f(-wingLen * flap, lift + 0.22f, 0.0f);

        glVertex3f(0.0f, lift, 0.0f);
        glVertex3f( wingLen * flap, lift + 0.22f, 0.0f);
    glEnd();

    glEnable(GL_LIGHTING);
    glPopMatrix();
}
static inline float fractf(float x) { return x - std::floor(x); }
static inline float hash11(float n) {
    return fractf(std::sin(n) * 43758.5453f);
}

static void drawFlockV(float ax, float ay, float az, int count, float spacing, float tBase, float dir = 1.0f)
{
    // V shaped around the anchor; each bird has phase offset
    for (int i = 0; i < count; ++i)
    {
        int side = (i & 1) ? 1 : -1;
        int rank = (i + 1) / 2;
        float dx = side * rank * spacing;
        float dz = rank * spacing * 0.6f;

        float wob = 0.8f * std::sin((tBase + i) * 0.9f + rank * 0.6f);
        float y = ay + 0.6f * std::sin(tBase * 0.7f + i * 0.4f);

        drawBird(ax + dx, y, az + dir * (dz + wob), 1.0f, tBase + i * 0.15f);
    }
}

static void drawStrayBirds(int n, float x0, float x1, float y0, float y1, float z0, float z1, float speed, float t)
{
    for (int i = 0; i < n; ++i)
    {
        // deterministic scatter that loops
        float u = hash11(100.0f + i);
        float v = hash11(200.0f + i);
        float w = hash11(300.0f + i);

        float spanX = x1 - x0, spanZ = z1 - z0;
        float loop = std::fmod(t * speed + u * 100.0f, 1.0f);

        float x = x0 + std::fmod(u * spanX + loop * spanX, spanX);
        float z = z0 + std::fmod(v * spanZ + loop * spanZ * (0.6f + 0.6f * w), spanZ);
        float y = y0 + v * (y1 - y0) + 1.2f * std::sin(t * 0.9f + i);

        float s = 0.8f + 0.6f * w;
        drawBird(x, y, z, s, t + i * 0.37f);
    }
}
static void drawSkyBirds()
{
    if (!(g.currentMode == 1 || g.currentMode == 3)) return; // morning or afternoon only

    float t = g.timeSec;

    // Sky bounds (match your world scale)
    const float X0 = -120.f, X1 = 120.f;
    const float Z0 = -160.f, Z1 = 160.f;
    const float Ylo = (g.currentMode == 1) ? 22.f : 26.f;   // a bit higher in afternoon
    const float Yhi = (g.currentMode == 1) ? 48.f : 56.f;

    // Drift direction & speed changes by time of day
    float drift = (g.currentMode == 1) ? 9.0f : 12.0f; // overall speed
    float sweep = std::fmod(t * drift, (X1 - X0) + 240.0f);

    // Two big flocks sweeping across the sky
    {
        float ax = X0 - 60.0f + sweep;                    // progress across X
        float ay = lerpf(Ylo, Yhi, 0.5f + 0.5f * std::sin(t * 0.15f));
        float az = -60.0f + 30.0f * std::sin(t * 0.11f);

        drawFlockV(ax,     ay, az, 11, 1.5f, t * 1.0f, +1.0f);
        drawFlockV(ax-40., ay+6.0f, az+24.0f, 9, 1.4f,  t * 1.1f, -1.0f);
    }

    // A few strays sprinkled around
    drawStrayBirds(14, X0, X1, Ylo, Yhi, Z0, Z1, (g.currentMode == 1 ? 0.06f : 0.08f), t);
}


// -------------------------- Drawing --------------------------
void drawSky()
{
    // Pretty sky dome with per-mode palettes (morning off-white, noon yellow)
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);

    glPushMatrix();
    glTranslatef(g.camTarget[0], g.camTarget[1], g.camTarget[2]);

    const int rings = 24;
    const int sectors = 48;
    const float R = 165.0f;

    for (int i = 0; i < rings; ++i)
    {
        float v0 = (float)i / (float)rings;
        float v1 = (float)(i + 1) / (float)rings;
        float p0 = v0 * (PI * 0.5f);
        float p1 = v1 * (PI * 0.5f);
        float y0 = std::sin(p0) * R, r0 = std::cos(p0) * R;
        float y1 = std::sin(p1) * R, r1 = std::cos(p1) * R;

        // Colors for the two latitudinal bands
        float r0c, g0c, b0c, r1c, g1c, b1c;

        if (g.currentMode == 4)
        {
            // Evening: deep blue to orange (animated by eveningSkyT)
            const float topR = 0.06f, topG = 0.10f, topB = 0.18f;
            const float horR = 1.00f, horG = 0.58f, horB = 0.18f;
            float t0 = smoothstep(0.0f, 1.0f, g.eveningSkyT);
            float k0 = (1.0f - v0);
            float k1 = (1.0f - v1);
            r0c = lerpf(0.12f, lerpf(topR, horR, k0), t0);
            g0c = lerpf(0.16f, lerpf(topG, horG, k0), t0);
            b0c = lerpf(0.28f, lerpf(topB, horB, k0), t0);
            r1c = lerpf(0.12f, lerpf(topR, horR, k1), t0);
            g1c = lerpf(0.16f, lerpf(topG, horG, k1), t0);
            b1c = lerpf(0.28f, lerpf(topB, horB, k1), t0);
        }
        else if (g.currentMode == 1)
        {
            // Morning: off‑white (pale cream), slightly warmer near horizon
            float tWarm = g.sunrisePhase; // 0..1
            float topR = 0.95f, topG = 0.94f, topB = 0.90f;
            float horR = 1.00f, horG = 0.96f, horB = 0.88f;
            float f0 = (1.0f - v0) * (0.6f + 0.4f * tWarm);
            float f1 = (1.0f - v1) * (0.6f + 0.4f * tWarm);
            r0c = lerpf(topR, horR, f0);
            g0c = lerpf(topG, horG, f0);
            b0c = lerpf(topB, horB, f0);
            r1c = lerpf(topR, horR, f1);
            g1c = lerpf(topG, horG, f1);
            b1c = lerpf(topB, horB, f1);
        }
        else if (g.currentMode == 2)
        {
            // Noon: bright blue at zenith, very pale near horizon, no birds
            float topR = 0.70f, topG = 0.85f, topB = 1.00f;
            float horR = 0.98f, horG = 0.98f, horB = 0.98f;
            float f0 = (1.0f - v0);
            float f1 = (1.0f - v1);
            r0c = lerpf(topR, horR, f0);
            g0c = lerpf(topG, horG, f0);
            b0c = lerpf(topB, horB, f0);
            r1c = lerpf(topR, horR, f1);
            g1c = lerpf(topG, horG, f1);
            b1c = lerpf(topB, horB, f1);
        }
        else if (g.currentMode == 3)
        {
            // Afternoon: warm golden, birds flying
            float topR = 1.00f, topG = 0.88f, topB = 0.55f;
            float horR = 1.00f, horG = 0.94f, horB = 0.70f;
            float f0 = (1.0f - v0);
            float f1 = (1.0f - v1);
            r0c = lerpf(topR, horR, f0);
            g0c = lerpf(topG, horG, f0);
            b0c = lerpf(topB, horB, f0);
            r1c = lerpf(topR, horR, f1);
            g1c = lerpf(topG, horG, f1);
            b1c = lerpf(topB, horB, f1);
        }
        else
        {
            // Night: dark blue
            float topR = 0.05f, topG = 0.08f, topB = 0.15f;
            float horR = 0.15f, horG = 0.20f, horB = 0.28f;
            float f0 = (1.0f - v0);
            float f1 = (1.0f - v1);
            r0c = lerpf(topR, horR, f0);
            g0c = lerpf(topG, horG, f0);
            b0c = lerpf(topB, horB, f0);
            r1c = lerpf(topR, horR, f1);
            g1c = lerpf(topG, horG, f1);
            b1c = lerpf(topB, horB, f1);
        }

        glBegin(GL_TRIANGLE_STRIP);
        for (int j = 0; j <= sectors; ++j)
        {
            float u = (float)j / (float)sectors * 2.0f * PI;
            glColor3f(r1c, g1c, b1c);
            glVertex3f(std::cos(u) * r1, y1, std::sin(u) * r1);
            glColor3f(r0c, g0c, b0c);
            glVertex3f(std::cos(u) * r0, y0, std::sin(u) * r0);
        }
        glEnd();
    }

    // --- Add clouds and birds per mode ---
    if (g.currentMode == 1)
    {
        // Morning: clouds and birds
        for (int i = 0; i < 4; ++i)
        {
            float x = -30.0f + i * 22.0f;
            float y = 38.0f + std::sin(g.timeSec * 0.5f + i) * 2.0f;
            float z = -40.0f + i * 18.0f;
            drawCloud(x, y, z, 1.0f + 0.2f * (i % 2));
        }
        for (int i = 0; i < 6; ++i)
        {
            float x = -25.0f + i * 12.0f + std::sin(g.timeSec * 0.7f + i) * 3.0f;
            float y = 55.0f + std::sin(g.timeSec * 0.8f + i) * 2.0f;
            float z = -60.0f + i * 10.0f;
            drawBird(x, y, z, 1.2f, g.timeSec * 0.4f + i);
        }
    }
    else if (g.currentMode == 2)
    {
        // Noon: fewer clouds, no birds
        for (int i = 0; i < 2; ++i)
        {
            float x = -20.0f + i * 30.0f;
            float y = 42.0f + std::sin(g.timeSec * 0.4f + i) * 1.5f;
            float z = -35.0f + i * 25.0f;
            drawCloud(x, y, z, 0.9f + 0.2f * i);
        }
    }
    else if (g.currentMode == 3)
    {
        // Afternoon: birds flying
        for (int i = 0; i < 7; ++i)
        {
            float x = -40.0f + i * 14.0f + std::sin(g.timeSec * 0.6f + i) * 2.5f;
            float y = 48.0f + std::sin(g.timeSec * 0.9f + i) * 2.0f;
            float z = -50.0f + i * 12.0f;
            drawBird(x, y, z, 1.0f, g.timeSec * 0.5f + i * 0.2f);
        }
    }
    else if (g.currentMode == 4)
    {
        // Evening: clouds and stars
        for (int i = 0; i < 3; ++i)
        {
            float x = -25.0f + i * 28.0f;
            float y = 36.0f + std::sin(g.timeSec * 0.5f + i) * 1.5f;
            float z = -38.0f + i * 20.0f;
            drawCloud(x, y, z, 1.0f + 0.15f * i);
        }
        drawStars();
    }
    else if (g.currentMode == 5)
    {
        // Night: moon, clouds, and stars
        for (int i = 0; i < 2; ++i)
        {
            float x = -18.0f + i * 36.0f;
            float y = 32.0f + std::sin(g.timeSec * 0.3f + i) * 1.2f;
            float z = -30.0f + i * 30.0f;
            drawCloud(x, y, z, 0.8f + 0.2f * i);
        }
        drawMoonAndStars();
        drawStars();
    }

    glPopMatrix();

    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glEnable(GL_LIGHTING);
}

void drawRoad()
{
    // if you had textures bound elsewhere, make sure they're off here
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);

    glBegin(GL_QUADS);
        // slightly darker than ground base
        // near: very dark ash
        glColor3f(0.035f, 0.035f, 0.035f);  glVertex3f(-6.0f, 0.01f, -200.0f);
        glColor3f(0.035f, 0.035f, 0.035f);  glVertex3f( 6.0f, 0.01f, -200.0f);
        // far: tiny lift to avoid perfectly flat tone
        glColor3f(0.060f, 0.060f, 0.060f);  glVertex3f( 6.0f, 0.01f,  200.0f);
        glColor3f(0.060f, 0.060f, 0.060f);  glVertex3f(-6.0f, 0.01f,  200.0f);
    glEnd();

    glEnable(GL_LIGHTING);




    // =====================================================================
    //                             OVERPASS
    //  Straight bridge crossing the main road vertically (along X) at z≈0
    // =====================================================================
    auto drawOverpass = [&]()
    {
        float yDeck = 3.6f;
        float halfLen = 24.0f;
        float halfW = 2.6f;

        // Deck slab
        glColor3f(0.06f, 0.06f, 0.07f);
        glPushMatrix();
        glTranslatef(0.0f, yDeck, 0.0f);
        drawUnitBox(halfLen * 2.0f, 0.30f, halfW * 2.0f); // thickness ~0.3
        glPopMatrix();

        // Guardrails
        glColor3f(0.25f, 0.25f, 0.28f);
        glPushMatrix();
        glTranslatef(0.0f, yDeck + 0.65f, halfW + 0.10f);
        drawUnitBox(halfLen * 2.0f, 0.12f, 0.25f);
        glPopMatrix();
        glPushMatrix();
        glTranslatef(0.0f, yDeck + 0.65f, -halfW - 0.10f);
        drawUnitBox(halfLen * 2.0f, 0.12f, 0.25f);
        glPopMatrix();

        // Pillars
        glColor3f(0.30f, 0.30f, 0.34f);
        for (int i = -2; i <= 2; ++i)
        {
            float px = i * 10.0f;
            glPushMatrix();
            glTranslatef(px, 0.0f, 1.6f);
            drawCylinderY(0.35f, yDeck - 0.05f, 14);
            glPopMatrix();
            glPushMatrix();
            glTranslatef(px, 0.0f, -1.6f);
            drawCylinderY(0.35f, yDeck - 0.05f, 14);
            glPopMatrix();
        }

        // Bright-white lights at evening/night
        if (g.currentMode >= 4)
        {
            auto pole = [&](float x)
            {
                glPushMatrix();
                glTranslatef(x, yDeck + 0.2f, 0.0f);
                // pole + arm
                glColor3f(0.55f, 0.55f, 0.60f);
                drawCylinderY(0.06f, 1.1f, 10);
                glTranslatef(0.0f, 1.1f, 0.0f);
                glRotatef(90, 0, 1, 0);
                drawCylinderY(0.04f, 0.8f, 10);
                glTranslatef(0.0f, -0.15f, 0.0f);
                // bulb
                glColor3f(0.95f, 0.98f, 1.0f);
                drawSphere(0.11f, 12, 10);
                // glow (bright white)
                glDisable(GL_LIGHTING);
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                float a = 0.50f + 0.25f * (0.5f + 0.5f * std::sin(g.timeSec * 4.0f + x * 0.2f));
                glColor4f(1.0f, 1.0f, 1.0f, a);
                glBegin(GL_TRIANGLE_FAN);
                glVertex3f(0, 0, 0.01f);
                for (int k = 0; k <= 24; ++k)
                {
                    float th = k * (2.0f * PI / 24.0f);
                    glVertex3f(std::cos(th) * 0.55f, std::sin(th) * 0.55f, 0.01f);
                }
                glEnd();
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glDisable(GL_BLEND);
                glEnable(GL_LIGHTING);
                glPopMatrix();
            };
            for (float x = -halfLen + 3.0f; x <= halfLen - 3.0f; x += 6.0f)
                pole(x);
        }
    };
    drawOverpass();

    // =====================================================================
    //                              FLYOVER
    //  Curved, angled elevated ramp with guardrails and bright-white lights
    //  Rendered as a ribbon along a parametric curve in XZ.
    // =====================================================================
    // Ensure the solid geometry (deck, piers, rails) writes to depth

    // before the halo fan
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);

    // IMPORTANT: halos shouldn't block later geometry, so don't write depth for the halo,
    // but keep depth TEST ON so halos don't bleed through the deck.
    glDepthMask(GL_FALSE);

    // ... draw the halo fan here ...

    // restore
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);

    auto drawFlyover = [&]() // =====================================================================
    //                              FLYOVER + RAMPS
    //  Curved, angled elevated ramp with guardrails and bright-white lights
    //  Ramps smoothly connect flyover down to the ground road on both ends.
    // =====================================================================
    {
        const int SEG = 40;     // flyover segmentation
        const float W = 5.2f;   // deck width
        const float H = 3.8f;   // base height above ground
        const float TH = 0.28f; // deck thickness

        // ---- Path for the flyover centerline (reused by ramps) ----
        auto path = [&](float t, float &x, float &y, float &z)
        {
            // t in [0,1]
            float z0 = -110.0f, z1 = 110.0f;
            z = z0 + (z1 - z0) * t;

            // Smooth S curve in X with an extra undulation
            x = -14.0f + 22.0f * std::sin(t * PI * 0.85f) + 5.0f * std::sin(t * PI * 2.0f);

            // Gentle grade over the span
            y = H + 0.7f * std::sin(t * PI);
        };

        // Compute a frame at t: position (x,y,z), forward tangent (tx,tz) in XZ, and lateral normal (nx,nz)
        auto frameXZ = [&](float t, float &x, float &y, float &z, float &tx, float &tz, float &nx, float &nz)
        {
            float x2, y2, z2;
            float t2 = std::min(1.0f, t + 1.0f / SEG);
            path(t, x, y, z);
            path(t2, x2, y2, z2);
            tx = x2 - x;
            tz = z2 - z;
            float len = std::max(0.0001f, std::sqrt(tx * tx + tz * tz));
            tx /= len;
            tz /= len;
            nx = -tz;
            nz = tx; // left normal
        };
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        // ---- Draw the flyover deck and guardrails (same as before, refactored to use path/frameXZ) ----
        auto ribbon = [&](bool top)
        {
            glColor3f(0.06f, 0.06f, 0.07f); // dark deck
            glBegin(GL_TRIANGLE_STRIP);
            for (int i = 0; i <= SEG; ++i)
            {
                float t = i / (float)SEG;
                float x, y, z, tx, tz, nx, nz;
                frameXZ(t, x, y, z, tx, tz, nx, nz);
                // mild banking
                float bank = 0.15f * std::sin(t * PI * 1.2f);
                float halfW = W * 0.5f;
                float yL = y + bank;
                float yR = y - bank;

                if (top)
                {
                    glVertex3f(x - nx * halfW, yL, z - nz * halfW);
                    glVertex3f(x + nx * halfW, yR, z + nz * halfW);
                }
                else
                { // underside skirt
                    glVertex3f(x - nx * halfW, yL - TH, z - nz * halfW);
                    glVertex3f(x + nx * halfW, yR - TH, z + nz * halfW);
                }
            }
            glEnd();
        };
        ribbon(true);
        ribbon(false);

        // Guardrails
        glColor3f(0.25f, 0.25f, 0.28f);
        glBegin(GL_TRIANGLE_STRIP);
        for (int i = 0; i <= SEG; ++i)
        {
            float t = i / (float)SEG;
            float x, y, z, tx, tz, nx, nz;
            frameXZ(t, x, y, z, tx, tz, nx, nz);
            float halfW = W * 0.5f;
            float bank = 0.15f * std::sin(t * PI * 1.2f);
            float yL = y + bank + 0.55f, yR = y - bank + 0.55f;
            glVertex3f(x - nx * halfW, yL, z - nz * halfW);
            glVertex3f(x + nx * halfW, yR, z + nz * halfW);
        }
        drawLaneLines();
        //drawZebraCrossing(-5.0f);   // example crossing before origin
        //drawZebraCrossing(15.0f);
        glEnd();

        // Support piers
        glColor3f(0.30f, 0.30f, 0.34f);
        for (int i = 0; i <= SEG; i += 6)
        {
            float t = i / (float)SEG;
            float x, y, z, tx, tz, nx, nz;
            frameXZ(t, x, y, z, tx, tz, nx, nz);
            glPushMatrix();
            glTranslatef(x, 0.0f, z);
            drawCylinderY(0.32f, y - 0.02f, 12);
            glPopMatrix();
        }

        // Bright-white lights along the flyover (evening/night)
        if (g.currentMode >= 4)
        {
            auto flyLight = [&](int i, float offsetSide)
            {
                float t = i / (float)SEG;
                float x, y, z, tx, tz, nx, nz;
                frameXZ(t, x, y, z, tx, tz, nx, nz);
                float halfW = W * 0.5f;
                float bx = x + nx * (offsetSide * halfW * 0.85f);
                float bz = z + nz * (offsetSide * halfW * 0.85f);
                float by = y + 0.9f;

                glPushMatrix();
                glTranslatef(bx, by, bz);
                glColor3f(0.55f, 0.55f, 0.60f);
                drawCylinderY(0.05f, 0.9f, 10);
                glTranslatef(0.0f, 0.9f, 0.0f);
                glColor3f(0.95f, 0.98f, 1.0f);
                drawSphere(0.10f, 12, 10);
                glDisable(GL_LIGHTING);
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                float a = 0.48f + 0.24f * (0.5f + 0.5f * std::sin(g.timeSec * 4.2f + i * 0.7f));
                glColor4f(1.0f, 1.0f, 1.0f, a);
                glBegin(GL_TRIANGLE_FAN);
                glVertex3f(0, 0, 0.01f);
                for (int k = 0; k <= 24; ++k)
                {
                    float th = k * (2.0f * PI / 24.0f);
                    glVertex3f(std::cos(th) * 0.50f, std::sin(th) * 0.50f, 0.01f);
                }
                glEnd();
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glDisable(GL_BLEND);
                glEnable(GL_LIGHTING);
                glPopMatrix();
            };
            for (int i = 2; i <= SEG - 2; i += 4)
            {
                flyLight(i, +1.0f);
                flyLight(i, -1.0f);
            }
        }

        // ------------------------- Vehicle RAMPS -------------------------
        // Build two ramps that connect the flyover down to ground y≈0.
        // Each ramp is a ribbon extruded along the path tangent direction.
        auto drawRamp = [&](float tAnchor, float dirSign)
        {
            // tAnchor near 0 for start ramp, near 1 for end ramp.
            // dirSign: -1.0 for start (go "backwards"), +1.0 for end (go "forwards")
            float x0, y0, z0, tx, tz, nx, nz;
            frameXZ(tAnchor, x0, y0, z0, tx, tz, nx, nz);
            if (dirSign < 0.0f)
            {
                tx = -tx;
                tz = -tz;
            } // ensure ramp extends outward

            const int RS = 24;      // ramp segments
            const float RL = 36.0f; // ramp length along tangent
            const float halfW = W * 0.5f;

            // Deck top
            glColor3f(0.06f, 0.06f, 0.07f);
            glBegin(GL_TRIANGLE_STRIP);
            for (int i = 0; i <= RS; ++i)
            {
                float s = i / (float)RS; // 0..1 along ramp
                float xi = x0 + tx * (dirSign * s * RL);
                float zi = z0 + tz * (dirSign * s * RL);
                float yi = lerpf(y0, 0.02f, s); // smoothly down to ground
                // small bank fades out toward ground
                float bank = (1.0f - s) * 0.12f;
                float yL = yi + bank, yR = yi - bank;

                glVertex3f(xi - nx * halfW, yL, zi - nz * halfW);
                glVertex3f(xi + nx * halfW, yR, zi + nz * halfW);
            }
            glEnd();

            // Underside thin skirt
            glBegin(GL_TRIANGLE_STRIP);
            for (int i = 0; i <= RS; ++i)
            {
                float s = i / (float)RS;
                float xi = x0 + tx * (dirSign * s * RL);
                float zi = z0 + tz * (dirSign * s * RL);
                float yi = lerpf(y0, 0.02f, s);
                float bank = (1.0f - s) * 0.12f;
                float yL = yi + bank - TH, yR = yi - bank - TH;

                glVertex3f(xi - nx * halfW, yL, zi - nz * halfW);
                glVertex3f(xi + nx * halfW, yR, zi + nz * halfW);
            }
            glEnd();

            // Guardrails
            glColor3f(0.25f, 0.25f, 0.28f);
            glBegin(GL_TRIANGLE_STRIP);
            for (int i = 0; i <= RS; ++i)
            {
                float s = i / (float)RS;
                float xi = x0 + tx * (dirSign * s * RL);
                float zi = z0 + tz * (dirSign * s * RL);
                float yi = lerpf(y0, 0.02f, s);
                float bank = (1.0f - s) * 0.12f;
                float yL = yi + bank + 0.55f, yR = yi - bank + 0.55f;
                glVertex3f(xi - nx * halfW, yL, zi - nz * halfW);
                glVertex3f(xi + nx * halfW, yR, zi + nz * halfW);
            }
            glEnd();

            // Short supports along the ramp (skip near ground)
            glColor3f(0.30f, 0.30f, 0.34f);
            for (int i = 2; i < RS; i += 5)
            {
                float s = i / (float)RS;
                float xi = x0 + tx * (dirSign * s * RL);
                float zi = z0 + tz * (dirSign * s * RL);
                float yi = lerpf(y0, 0.02f, s);
                if (yi > 0.6f)
                { // only where tall enough
                    glPushMatrix();
                    glTranslatef(xi, 0.0f, zi);
                    drawCylinderY(0.26f, yi - 0.02f, 10);
                    glPopMatrix();
                }
            }

            // Bright-white lights along the ramp (evening/night)
            if (g.currentMode >= 4)
            {
                auto rampLight = [&](int i, float side)
                {
                    float s = i / (float)RS;
                    float xi = x0 + tx * (dirSign * s * RL);
                    float zi = z0 + tz * (dirSign * s * RL);
                    float yi = lerpf(y0, 0.02f, s);
                    float bx = xi + nx * (side * halfW * 0.85f);
                    float bz = zi + nz * (side * halfW * 0.85f);
                    float by = yi + 0.9f;

                    glPushMatrix();
                    glTranslatef(bx, by, bz);
                    glColor3f(0.55f, 0.55f, 0.60f);
                    drawCylinderY(0.05f, 0.9f, 10);
                    glTranslatef(0.0f, 0.9f, 0.0f);
                    glColor3f(0.95f, 0.98f, 1.0f);
                    drawSphere(0.10f, 12, 10);
                    glDisable(GL_LIGHTING);
                    glEnable(GL_BLEND);
                    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                    float a = 0.50f + 0.25f * (0.5f + 0.5f * std::sin(g.timeSec * 4.0f + s * 18.0f));
                    glColor4f(1.0f, 1.0f, 1.0f, a);
                    glBegin(GL_TRIANGLE_FAN);
                    glVertex3f(0, 0, 0.01f);
                    for (int k = 0; k <= 24; ++k)
                    {
                        float th = k * (2.0f * PI / 24.0f);
                        glVertex3f(std::cos(th) * 0.50f, std::sin(th) * 0.50f, 0.01f);
                    }
                    glEnd();
                    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                    glDisable(GL_BLEND);
                    glEnable(GL_LIGHTING);
                    glPopMatrix();
                };
                for (int i = 2; i <= RS - 2; i += 4)
                {
                    rampLight(i, +1.0f);
                    rampLight(i, -1.0f);
                }
            }
        };

        // Build ramps at both ends of the flyover
        drawRamp(0.02f, -1.0f); // start end, extend backward to ground
        drawRamp(0.98f, +1.0f); // far end, extend forward to ground
    };

    drawFlyover();

    // -------- Morning bus stop marker (from your original) --------
    if (g.currentMode == 1)
    {
        glDisable(GL_LIGHTING);
        glColor3f(0.2f, 0.6f, 1.0f);
        glBegin(GL_QUADS);
        glVertex3f(-2.4f, 0.03f, 3.8f);
        glVertex3f(-1.1f, 0.03f, 3.8f);
        glVertex3f(-1.1f, 0.03f, 6.2f);
        glVertex3f(-2.4f, 0.03f, 6.2f);
        glEnd();
        glEnable(GL_LIGHTING);
    }

    // -------- Crosswalk stays (Afternoon only) --------
    if (g.currentMode == 3)
        drawCrosswalk();
}

void drawCrosswalk()
{
    glDisable(GL_LIGHTING);

    // Slight pulse in afternoon to draw attention to crossing
    float pulse = (g.currentMode == 3) ? (0.85f + 0.15f * (0.5f + 0.5f * std::sin(g.timeSec * 4.0f))) : 1.0f;

    // Zebra stripes
    glColor3f(0.95f * pulse, 0.95f * pulse, 0.95f * pulse);
    for (float z = -2.5f; z <= 2.5f; z += 0.5f)
    {
        glBegin(GL_QUADS);
        glVertex3f(-7.5f, 0.025f, z - 0.18f);
        glVertex3f(7.5f, 0.025f, z - 0.18f);
        glVertex3f(7.5f, 0.025f, z + 0.18f);
        glVertex3f(-7.5f, 0.025f, z + 0.18f);
        glEnd();
    }

    // Thick stop lines on both sides of the zebra
    glColor3f(0.94f, 0.94f, 0.94f);
    glBegin(GL_QUADS); // near side
    glVertex3f(-7.5f, 0.026f, -3.0f);
    glVertex3f(7.5f, 0.026f, -3.0f);
    glVertex3f(7.5f, 0.026f, -2.7f);
    glVertex3f(-7.5f, 0.026f, -2.7f);
    glEnd();
    glBegin(GL_QUADS); // far side
    glVertex3f(-7.5f, 0.026f, 2.7f);
    glVertex3f(7.5f, 0.026f, 2.7f);
    glVertex3f(7.5f, 0.026f, 3.0f);
    glVertex3f(-7.5f, 0.026f, 3.0f);
    glEnd();

    // Optional chevrons (small triangles) at the edges for style
    glColor3f(0.90f * pulse, 0.90f * pulse, 0.95f * pulse);
    for (float x = -7.2f; x <= 7.2f; x += 1.2f)
    {
        glBegin(GL_TRIANGLES);
        glVertex3f(x - 0.25f, 0.026f, -2.9f);
        glVertex3f(x + 0.25f, 0.026f, -2.9f);
        glVertex3f(x, 0.026f, -2.5f);
        glEnd();
        glBegin(GL_TRIANGLES);
        glVertex3f(x - 0.25f, 0.026f, 2.9f);
        glVertex3f(x + 0.25f, 0.026f, 2.9f);
        glVertex3f(x, 0.026f, 2.5f);
        glEnd();
    }

    glEnable(GL_LIGHTING);
}

void drawStreetShoulders()
{
    // ---------- Base shoulders ----------
    glColor3f(0.28f, 0.28f, 0.28f);
    glBegin(GL_QUADS); // left
    glVertex3f(-9.0f, 0.01f, -160.0f);
    glVertex3f(-7.5f, 0.01f, -160.0f);
    glVertex3f(-7.5f, 0.01f, 160.0f);
    glVertex3f(-9.0f, 0.01f, 160.0f);
    glEnd();
    glBegin(GL_QUADS); // right
    glVertex3f(9.0f, 0.01f, -160.0f);
    glVertex3f(7.5f, 0.01f, -160.0f);
    glVertex3f(7.5f, 0.01f, 160.0f);
    glVertex3f(9.0f, 0.01f, 160.0f);
    glEnd();

    // ---------- Outer chamfer highlight (sells bevel) ----------
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    auto bevel = [&](float xOuter, float xInner)
    {
        glBegin(GL_QUADS);
        glColor4f(1.0f, 1.0f, 1.0f, 0.04f);
        glVertex3f(xOuter, 0.0105f, -160.0f);
        glColor4f(1.0f, 1.0f, 1.0f, 0.00f);
        glVertex3f(xInner, 0.0105f, -160.0f);
        glColor4f(1.0f, 1.0f, 1.0f, 0.00f);
        glVertex3f(xInner, 0.0105f, 160.0f);
        glColor4f(1.0f, 1.0f, 1.0f, 0.04f);
        glVertex3f(xOuter, 0.0105f, 160.0f);
        glEnd();
    };
    bevel(-12.0f, -9.0f); // left outer edge
    bevel(12.0f, 9.0f);   // right outer edge

    // ---------- Gutters (thin darker strip near curb) ----------
    glColor3f(0.20f, 0.20f, 0.22f);
    glBegin(GL_QUADS);
    glVertex3f(-9.0f, 0.011f, -160.0f);
    glVertex3f(-8.7f, 0.011f, -160.0f);
    glVertex3f(-8.7f, 0.011f, 160.0f);
    glVertex3f(-9.0f, 0.011f, 160.0f);
    glEnd();
    glBegin(GL_QUADS);
    glVertex3f(9.0f, 0.011f, -160.0f);
    glVertex3f(8.7f, 0.011f, -160.0f);
    glVertex3f(8.7f, 0.011f, 160.0f);
    glVertex3f(9.0f, 0.011f, 160.0f);
    glEnd();

    // ---------- AO/wear strip toward the curb ----------
    auto edgeAO = [&](float xCurb, float dir)
    {
        glBegin(GL_QUADS);
        glColor4f(0.0f, 0.0f, 0.0f, 0.20f);
        glVertex3f(xCurb, 0.0112f, -160.0f);
        glColor4f(0.0f, 0.0f, 0.0f, 0.00f);
        glVertex3f(xCurb - 0.45f * dir, 0.0112f, -160.0f);
        glColor4f(0.0f, 0.0f, 0.0f, 0.00f);
        glVertex3f(xCurb - 0.45f * dir, 0.0112f, 160.0f);
        glColor4f(0.0f, 0.0f, 0.0f, 0.20f);
        glVertex3f(xCurb, 0.0112f, 160.0f);
        glEnd();
    };
    edgeAO(-7.5f, +1.0f);
    edgeAO(7.5f, -1.0f);

    // ---------- Drain grates every ~40 units ----------
    auto grate = [](float x, float z)
    {
        glColor3f(0.12f, 0.12f, 0.13f);
        glBegin(GL_QUADS); // plate
        glVertex3f(x - 0.45f, 0.012f, z - 0.30f);
        glVertex3f(x + 0.45f, 0.012f, z - 0.30f);
        glVertex3f(x + 0.45f, 0.012f, z + 0.30f);
        glVertex3f(x - 0.45f, 0.012f, z + 0.30f);
        glEnd();
        glColor3f(0.06f, 0.06f, 0.07f); // slots
        for (int i = 0; i < 6; ++i)
        {
            float dx = -0.36f + i * 0.15f;
            glBegin(GL_QUADS);
            glVertex3f(x + dx - 0.03f, 0.013f, z - 0.26f);
            glVertex3f(x + dx + 0.03f, 0.013f, z - 0.26f);
            glVertex3f(x + dx + 0.03f, 0.013f, z + 0.26f);
            glVertex3f(x + dx - 0.03f, 0.013f, z + 0.26f);
            glEnd();
        }
    };
    for (float z = -120.0f; z <= 120.0f; z += 40.0f)
    {
        grate(-8.8f, z);
        grate(8.8f, z + 20.0f);
    }

    // ---------- Night/evening amber studs with gentle pulse ----------
    if (g.currentMode >= 4)
    {
        float pulse = 0.75f + 0.25f * (0.5f + 0.5f * std::sin(g.timeSec * 3.5f));
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        glColor4f(1.0f, 0.90f, 0.35f, 0.18f * pulse); // bright warm amber
        for (float z = -150.0f; z < 150.0f; z += 18.0f)
        {
            // left markers
            glBegin(GL_TRIANGLE_FAN);
            glVertex3f(-8.70f, 0.014f, z);
            for (int k = 0; k <= 16; ++k)
            {
                float a = k * (2.0f * PI / 16.0f);
                glVertex3f(-8.70f + std::cos(a) * 0.16f, 0.014f, z + std::sin(a) * 0.12f);
            }
            glEnd();
            // right markers (staggered)
            glBegin(GL_TRIANGLE_FAN);
            glVertex3f(8.70f, 0.014f, z + 9.0f);
            for (int k = 0; k <= 16; ++k)
            {
                float a = k * (2.0f * PI / 16.0f);
                glVertex3f(8.70f + std::cos(a) * 0.16f, 0.014f, z + 9.0f + std::sin(a) * 0.12f);
            }
            glEnd();
        }
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    // ---------- A few wet puddles at evening/night (soft shimmer) ----------
    if (g.currentMode >= 4)
    {
        auto puddle = [&](float xCenter, float zCenter, float rx, float rz, float aBase)
        {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            float tw = 0.6f + 0.4f * (0.5f + 0.5f * std::sin(g.timeSec * 2.0f + zCenter * 0.1f));
            glColor4f(1.0f, 0.95f, 0.85f, aBase * 0.25f * tw); // warm reflection tint
            glBegin(GL_TRIANGLE_FAN);
            glVertex3f(xCenter, 0.012f, zCenter);
            for (int i = 0; i <= 28; ++i)
            {
                float a = i * (2.0f * PI / 28.0f);
                float px = xCenter + std::cos(a) * rx;
                float pz = zCenter + std::sin(a) * rz;
                glVertex3f(px, 0.012f, pz);
            }
            glEnd();
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        };
        // a few tasteful spots along both sides
        puddle(-8.2f, -48.0f, 0.55f, 0.35f, 0.35f);
        puddle(8.1f, -5.0f, 0.65f, 0.38f, 0.30f);
        puddle(-8.4f, 62.0f, 0.50f, 0.32f, 0.28f);
    }

    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
}

void drawCurbs()
{
    // ----- LEFT & RIGHT CURBS (beveled: vertical face + top cap) -----
    auto curb = [&](float x0, float x1) { // x0 outer (sidewalk), x1 inner (road)
        // Vertical face (slightly darker)
        glColor3f(0.48f, 0.48f, 0.50f);
        glBegin(GL_QUADS);
        glVertex3f(x0, 0.00f, -160.0f);
        glVertex3f(x0, 0.20f, -160.0f);
        glVertex3f(x1, 0.20f, 160.0f);
        glVertex3f(x1, 0.00f, 160.0f);
        glEnd();
        // Top cap (a bit lighter, reads as bevel)
        glColor3f(0.58f, 0.58f, 0.60f);
        glBegin(GL_QUADS);
        glVertex3f(x0, 0.20f, -160.0f);
        glVertex3f(x1, 0.20f, -160.0f);
        glVertex3f(x1, 0.20f, 160.0f);
        glVertex3f(x0, 0.20f, 160.0f);
        glEnd();
    };
    curb(-9.0f, -7.5f);
    curb(9.0f, 7.5f);

    // ----- Safety curb paint (red/white) around the crosswalk zone -----
    auto paintBlocks = [&](float xFace)
    {
        glDisable(GL_LIGHTING);
        float zStart = -8.0f, zEnd = 8.0f, block = 0.8f;
        for (float z = zStart; z < zEnd; z += block)
        {
            bool red = (((int)std::floor((z - zStart) / block)) % 2) == 0;
            glColor3f(red ? 0.95f : 0.95f, red ? 0.25f : 0.95f, red ? 0.25f : 0.95f);
            glBegin(GL_QUADS); // draw on the vertical face
            glVertex3f(xFace, 0.02f, z);
            glVertex3f(xFace, 0.20f, z);
            glVertex3f(xFace, 0.20f, z + block * 0.9f);
            glVertex3f(xFace, 0.02f, z + block * 0.9f);
            glEnd();
        }
        glEnable(GL_LIGHTING);
    };
    paintBlocks(-7.5f); // left curb face toward road
    paintBlocks(7.5f);  // right curb face toward road

    // ----- Soft AO at the road edge (dark strip that sells contact) -----
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    auto aoStrip = [&](float xInner, int side) { // side=-1 left, +1 right
        float xOuter = xInner + 0.35f * side;
        glBegin(GL_QUADS);
        glColor4f(0.0f, 0.0f, 0.0f, 0.22f);
        glVertex3f(xInner, 0.005f, -160.0f);
        glColor4f(0.0f, 0.0f, 0.0f, 0.02f);
        glVertex3f(xOuter, 0.005f, -160.0f);
        glColor4f(0.0f, 0.0f, 0.0f, 0.02f);
        glVertex3f(xOuter, 0.005f, 160.0f);
        glColor4f(0.0f, 0.0f, 0.0f, 0.22f);
        glVertex3f(xInner, 0.005f, 160.0f);
        glEnd();
    };
    aoStrip(-7.5f, -1);
    aoStrip(7.5f, 1);

    // ----- Tiny LED studs at night along the curb line (subtle glow) -----
    if (g.currentMode >= 4)
    {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        float pulse = 0.5f + 0.5f * std::sin(g.timeSec * 3.0f);
        for (float z = -150.0f; z <= 150.0f; z += 12.0f)
        {
            auto stud = [&](float x)
            {
                glColor4f(1.0f, 0.95f, 0.7f, 0.18f + 0.06f * pulse);
                glBegin(GL_TRIANGLE_FAN);
                glVertex3f(x, 0.012f, z);
                for (int k = 0; k <= 16; ++k)
                {
                    float a = k * (2.0f * PI / 16.0f);
                    glVertex3f(x + std::cos(a) * 0.10f, 0.012f, z + std::sin(a) * 0.08f);
                }
                glEnd();
            };
            stud(-7.55f);
            stud(7.55f);
        }
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
}

void drawRoadDividers()
{
    glDisable(GL_LIGHTING);

    // ---------- Solid yellow edge lines ----------
    auto yellowEdge = [&](float x)
    {
        glColor3f(0.96f, 0.86f, 0.22f); // warm yellow
        glBegin(GL_QUADS);
        glVertex3f(x - 0.05f, 0.020f, -160.0f);
        glVertex3f(x + 0.05f, 0.020f, -160.0f);
        glVertex3f(x + 0.05f, 0.020f, 160.0f);
        glVertex3f(x - 0.05f, 0.020f, 160.0f);
        glEnd();

        // subtle night halo
        if (g.currentMode >= 4)
        {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            glColor4f(1.0f, 1.0f, 0.6f, 0.08f);
            glBegin(GL_QUADS);
            glVertex3f(x - 0.18f, 0.021f, -160.0f);
            glVertex3f(x + 0.18f, 0.021f, -160.0f);
            glVertex3f(x + 0.18f, 0.021f, 160.0f);
            glVertex3f(x - 0.18f, 0.021f, 160.0f);
            glEnd();
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDisable(GL_BLEND);
        }
    };
    // place edge lines just inside the road width
    yellowEdge(-7.45f);
    yellowEdge(7.45f);

    // ---------- Broken white lines (center + lane splits) ----------
    auto dashedWhite = [&](float x, float dashLen, float gapLen)
    {
        float z = -150.0f;
        while (z < 150.0f)
        {
            float z0 = z;
            float z1 = std::min(z + dashLen, 150.0f);

            glColor3f(0.95f, 0.95f, 0.98f);
            glBegin(GL_QUADS);
            glVertex3f(x - 0.17f, 0.020f, z0);
            glVertex3f(x + 0.17f, 0.020f, z0);
            glVertex3f(x + 0.17f, 0.020f, z1);
            glVertex3f(x - 0.17f, 0.020f, z1);
            glEnd();

            // tiny wear fade on the edges
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glBegin(GL_QUADS);
            glColor4f(0.0f, 0.0f, 0.0f, 0.15f);
            glVertex3f(x - 0.21f, 0.021f, z0);
            glColor4f(0.0f, 0.0f, 0.0f, 0.00f);
            glVertex3f(x - 0.14f, 0.021f, z0);
            glColor4f(0.0f, 0.0f, 0.0f, 0.00f);
            glVertex3f(x - 0.14f, 0.021f, z1);
            glColor4f(0.0f, 0.0f, 0.0f, 0.15f);
            glVertex3f(x - 0.21f, 0.021f, z1);

            glColor4f(0.0f, 0.0f, 0.0f, 0.15f);
            glVertex3f(x + 0.21f, 0.021f, z0);
            glColor4f(0.0f, 0.0f, 0.0f, 0.00f);
            glVertex3f(x + 0.14f, 0.021f, z0);
            glColor4f(0.0f, 0.0f, 0.0f, 0.00f);
            glVertex3f(x + 0.14f, 0.021f, z1);
            glColor4f(0.0f, 0.0f, 0.0f, 0.15f);
            glVertex3f(x + 0.21f, 0.021f, z1);
            glEnd();

            // faint night glow
            if (g.currentMode >= 4)
            {
                glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                glColor4f(1.0f, 1.0f, 1.0f, 0.08f);
                glBegin(GL_QUADS);
                glVertex3f(x - 0.33f, 0.022f, z0);
                glVertex3f(x + 0.33f, 0.022f, z0);
                glVertex3f(x + 0.33f, 0.022f, z1);
                glVertex3f(x - 0.33f, 0.022f, z1);
                glEnd();
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            }
            glDisable(GL_BLEND);

            z += dashLen + gapLen;
        }
    };

    // Center + two lane split dashes (fits your 4-lane setup)
    // Tune dash/gap to taste.
    dashedWhite(0.0f, 4.0f, 5.0f);  // center
    dashedWhite(-3.5f, 4.0f, 5.0f); // left split
    dashedWhite(3.5f, 4.0f, 5.0f);  // right split

    glEnable(GL_LIGHTING);
}

void drawSidewalks()
{
    auto sidewalk = [&](float x0, float x1) { // x0 outer edge, x1 curb edge
        // Base slab
        glColor3f(0.42f, 0.42f, 0.44f);
        glBegin(GL_QUADS);
        glVertex3f(x0, 0.000f, -160.0f);
        glVertex3f(x1, 0.000f, -160.0f);
        glVertex3f(x1, 0.000f, 160.0f);
        glVertex3f(x0, 0.000f, 160.0f);
        glEnd();

        // Edge darkening near curb for depth
        glDisable(GL_LIGHTING);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        float dir = (x1 > x0) ? 1.0f : -1.0f;
        glBegin(GL_QUADS);
        glColor4f(0.0f, 0.0f, 0.0f, 0.18f);
        glVertex3f(x1, 0.001f, -160.0f);
        glColor4f(0.0f, 0.0f, 0.0f, 0.00f);
        glVertex3f(x1 - 0.40f * dir, 0.001f, -160.0f);
        glColor4f(0.0f, 0.0f, 0.0f, 0.00f);
        glVertex3f(x1 - 0.40f * dir, 0.001f, 160.0f);
        glColor4f(0.0f, 0.0f, 0.0f, 0.18f);
        glVertex3f(x1, 0.001f, 160.0f);
        glEnd();

        // Tiled pavers (grid seams)
        glColor4f(0.10f, 0.10f, 0.12f, 0.25f);
        float tileW = 0.60f, tileH = 1.20f;
        // vertical seams
        for (float x = (x0 < x1 ? x0 : x1) + tileW; x < (x0 < x1 ? x1 : x0); x += tileW)
        {
            glBegin(GL_QUADS);
            glVertex3f(x - 0.015f, 0.0015f, -160.0f);
            glVertex3f(x + 0.015f, 0.0015f, -160.0f);
            glVertex3f(x + 0.015f, 0.0015f, 160.0f);
            glVertex3f(x - 0.015f, 0.0015f, 160.0f);
            glEnd();
        }
        // horizontal seams
        for (float z = -160.0f; z <= 160.0f; z += tileH)
        {
            glBegin(GL_QUADS);
            glVertex3f(x0, 0.0015f, z - 0.015f);
            glVertex3f(x1, 0.0015f, z - 0.015f);
            glVertex3f(x1, 0.0015f, z + 0.015f);
            glVertex3f(x0, 0.0015f, z + 0.015f);
            glEnd();
        }

        // Subtle variation bands to break monotony
        glColor4f(0.02f, 0.02f, 0.025f, 0.10f);
        for (float z = -140.0f; z <= 140.0f; z += 20.0f)
        {
            glBegin(GL_QUADS);
            glVertex3f(x0, 0.0012f, z - 1.0f);
            glVertex3f(x1, 0.0012f, z - 1.0f);
            glVertex3f(x1, 0.0012f, z + 1.0f);
            glVertex3f(x0, 0.0012f, z + 1.0f);
            glEnd();
        }

        glDisable(GL_BLEND);
        glEnable(GL_LIGHTING);
    };

    // Left and right sidewalks
    sidewalk(-12.0f, -9.0f);
    sidewalk(12.0f, 9.0f);
}

void drawHills()
{
    // ---- Color function with distance fade + height tint ----
    auto hillColor = [&](float y, float z)
    {
        // distance fade (atmospheric perspective) and height tint
        float dist = (z + 160.0f) / 320.0f; // 0=far, 1=near
        float hT   = clampf((y - 1.0f) / 6.0f, 0.0f, 1.0f);

        // Base palette varies slightly by time of day
        float baseR = 0.18f, baseG = 0.46f, baseB = 0.24f;
        if (g.currentMode == 1) { // morning warm
            baseR += 0.03f; baseG += 0.04f; baseB += 0.02f;
        }
        if (g.currentMode >= 4) { // evening/night cooler
            baseR *= 0.85f; baseG *= 0.90f; baseB *= 0.95f;
        }

        // Blend toward sky-ish tone with distance
        float skyR = 0.40f, skyG = 0.55f, skyB = 0.70f;
        float r = lerpf(baseR, skyR, 0.35f * (1.0f - dist));
        float gC= lerpf(baseG, skyG, 0.30f * (1.0f - dist));
        float b = lerpf(baseB, skyB, 0.25f * (1.0f - dist));

        // Slight height highlight
        r  = lerpf(r,  r  + 0.07f, hT);
        gC = lerpf(gC, gC + 0.08f, hT);
        b  = lerpf(b,  b  + 0.05f, hT * 0.7f);

        glColor3f(r, gC, b);
    };

    const int   segs = 48;                // smoother than 32
    const float z0   = -160.0f, z1 = 160.0f;
    const float dz   = (z1 - z0) / segs;

    // ---- LEFT HILL STRIP ----
    glBegin(GL_TRIANGLE_STRIP);
    for (int i = 0; i <= segs; ++i)
    {
        float z = z0 + i * dz;
        // gentle animated breeze ripple
        float wave   = 0.25f * std::sin(0.25f * i + g.timeSec * 0.25f)
                     + 0.18f * std::sin(0.13f * i + 1.4f);
        float height = 2.8f + 1.6f * std::sin(0.20f * i)
                             + 1.1f * std::sin(0.09f * i + 1.0f) + wave;

        hillColor(height, z);
        glVertex3f(-30.0f, height, z);
        hillColor(0.0f, z);
        glVertex3f(-20.0f, 0.0f, z);
    }
    glEnd();

    // ---- RIGHT HILL STRIP ----
    glBegin(GL_TRIANGLE_STRIP);
    for (int i = 0; i <= segs; ++i)
    {
        float z = z0 + i * dz;
        float wave   = 0.22f * std::cos(0.23f * i + g.timeSec * 0.22f)
                     + 0.18f * std::sin(0.15f * i + 0.5f);
        float height = 3.0f + 1.4f * std::cos(0.19f * i)
                             + 1.0f * std::sin(0.12f * i + 0.4f) + wave;

        hillColor(height, z);
        glVertex3f( 30.0f, height, z);
        hillColor(0.0f, z);
        glVertex3f( 20.0f, 0.0f, z);
    }
    glEnd();

    // ---- RIDGE LINES (accent) ----
    glDisable(GL_LIGHTING);
    glLineWidth(2.0f);
    glColor4f(0.08f, 0.10f, 0.10f, 0.35f);

    glBegin(GL_LINE_STRIP); // left crest
    for (int i = 0; i <= segs; ++i)
    {
        float z = z0 + i * dz;
        float h = 2.8f + 1.6f * std::sin(0.20f * i)
                       + 1.1f * std::sin(0.09f * i + 1.0f)
                       + 0.25f * std::sin(0.25f * i + g.timeSec * 0.25f);
        glVertex3f(-30.0f, h + 0.02f, z);
    }
    glEnd();

    glBegin(GL_LINE_STRIP); // right crest
    for (int i = 0; i <= segs; ++i)
    {
        float z = z0 + i * dz;
        float h = 3.0f + 1.4f * std::cos(0.19f * i)
                       + 1.0f * std::sin(0.12f * i + 0.4f)
                       + 0.22f * std::cos(0.23f * i + g.timeSec * 0.22f);
        glVertex3f(30.0f, h + 0.02f, z);
    }
    glEnd();

    // ---- BASE AO (soft grounding where hills meet ground) ----
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    auto baseAO = [&](float x0, float x1)
    {
        glBegin(GL_QUADS);
        glColor4f(0.0f, 0.0f, 0.0f, 0.20f);
        glVertex3f(x0, 0.001f, -160.0f);
        glColor4f(0.0f, 0.0f, 0.0f, 0.00f);
        glVertex3f(x1, 0.001f, -160.0f);
        glColor4f(0.0f, 0.0f, 0.0f, 0.00f);
        glVertex3f(x1, 0.001f,  160.0f);
        glColor4f(0.0f, 0.0f, 0.0f, 0.20f);
        glVertex3f(x0, 0.001f,  160.0f);
        glEnd();
    };
    baseAO(-20.0f, -18.5f);
    baseAO( 20.0f,  18.5f);

    // ---- WILDFLOWERS (deterministic scatter, day only) ----
    if (g.currentMode <= 3)
    {
        // tiny hash for stable pseudo‑random without std::rand()
        auto h01 = [](int x)->float {
            unsigned u = (unsigned)x;
            u ^= u * 747796405u;
            u ^= u * 2891336453u;
            u ^= u >> 16;
            return (u & 0xFFFFFF) / float(0xFFFFFF);
        };

        glPointSize(2.0f);
        glBegin(GL_POINTS);

        // left band
        for (int i = 0; i < 140; ++i)
        {
            float u = h01(101 + i);
            float v = h01(303 + i);
            float x = lerpf(-29.8f, -20.4f, u);
            float z = lerpf(-150.0f, 150.0f, v);
            if (z < -120.0f || z > 120.0f) continue;

            float p = h01(707 + i);
            float cr, cg, cb;
            if (p < 0.33f)      { cr=0.95f; cg=0.35f; cb=0.35f; } // red
            else if (p < 0.66f) { cr=0.98f; cg=0.85f; cb=0.30f; } // yellow
            else                { cr=0.85f; cg=0.30f; cb=0.90f; } // magenta
            glColor4f(cr, cg, cb, 0.85f);
            glVertex3f(x, 0.02f, z);
        }

        // right band
        for (int i = 0; i < 140; ++i)
        {
            float u = h01(1001 + i);
            float v = h01(1303 + i);
            float x = lerpf(20.2f, 29.6f, u);
            float z = lerpf(-150.0f, 150.0f, v);
            if (z < -120.0f || z > 120.0f) continue;

            float p = h01(1707 + i);
            float cr, cg, cb;
            if (p < 0.33f)      { cr=0.95f; cg=0.35f; cb=0.35f; }
            else if (p < 0.66f) { cr=0.98f; cg=0.85f; cb=0.30f; }
            else                { cr=0.85f; cg=0.30f; cb=0.90f; }
            glColor4f(cr, cg, cb, 0.85f);
            glVertex3f(x, 0.02f, z);
        }

        glEnd();
    }

    // restore state
    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
    glLineWidth(1.0f);
}


void drawTree(float x, float z, float scale = 1.0f)
{
    glPushMatrix();
    glTranslatef(x, 0.0f, z);

    glColor3f(0.32f, 0.20f, 0.10f); // Modified trunk color for darker brown
    glPushMatrix();
    glTranslatef(0.0f, 1.4f * scale, 0.0f); // Slightly taller trunk
    drawCylinderY(0.15f * scale, 2.4f * scale, 16);
    glPopMatrix();

    glColor3f(0.12f, 0.42f, 0.16f); // Modified foliage color for deeper green
    glPushMatrix();
    glTranslatef(0.0f, 3.8f * scale, 0.0f);
    drawSphere(1.05f * scale, 18, 14);
    glTranslatef(0.55f * scale, -0.15f * scale, 0.25f * scale);
    drawSphere(0.75f * scale, 16, 12);
    glTranslatef(-0.95f * scale, 0.10f * scale, -0.35f * scale);
    drawSphere(0.85f * scale, 16, 12);
    glTranslatef(0.4f * scale, 1.0f * scale, 0.1f * scale); // Added extra foliage layer
    drawSphere(0.6f * scale, 14, 10);
    glPopMatrix();

    glPopMatrix();
}

void drawTrees()
{
    for (int i = 0; i < 14; ++i)
    {
        float z = -120.0f + i * 18.0f + (i % 3 - 1) * 2.0f;                // Added slight random offset
        float s = 0.9f + 0.2f * ((i % 3) - 1) + 0.1f * std::sin(i * 0.5f); // Added variation in scale
        drawTree(-17.0f + (i % 4 - 2) * 0.5f, z, s);                       // Slight x offset for variety
        drawTree(17.0f + (i % 4 - 2) * 0.5f, z + 9.0f, s * 1.1f);
    }
}
// Draw grass + flower gardens in front of buildings on both sides of the road,
// plus a low transparent glass railing along the footpath edge.
// Assumes Y=0 is ground, road spans roughly z∈[-4,4], footpaths near ±4.3,
// buildings around ±6.5 to ±7.0.
// Horizontal gardens that run ALONG Z with a thin X width in front of both building rows.
// Designed for scenes where traffic moves along Z and buildings sit near x≈±6.5..±7.5.
// Includes layered grass, hedges, flower clumps, some bushes, stepping stones,
// and a glass railing with posts along the footpath edge.
void drawGarden()
{
    auto rand01 = [](int seed)->float {
        seed = (seed ^ 0x9E3779B9) * 2654435761u;
        seed ^= (seed >> 16);
        return (seed & 0xFFFF) / 65535.0f;
    };

    auto drawGrassStrip = [](float xMin, float xMax, float zMin, float zMax, float y=0.002f)
    {
        glDisable(GL_LIGHTING);
        glBegin(GL_QUADS);
        // base grass
        glColor3f(0.11f, 0.42f, 0.17f);
        glVertex3f(xMin, y, zMin); glVertex3f(xMax, y, zMin);
        glVertex3f(xMax, y, zMax); glVertex3f(xMin, y, zMax);
        // lighter pass (subtle variation band)
        glColor3f(0.14f, 0.50f, 0.20f);
        float xm = (xMin*0.6f + xMax*0.4f);
        glVertex3f(xm,   y+0.0006f, zMin);
        glVertex3f(xMax, y+0.0006f, zMin);
        glVertex3f(xMax, y+0.0006f, zMax);
        glVertex3f(xm,   y+0.0006f, zMax);
        glEnd();
        glEnable(GL_LIGHTING);
    };

    auto drawHedgeLine = [](float x, float zMin, float zMax, float height=0.65f, float thickness=0.35f)
    {
        // continuous low hedge as a row of overlapping spheres
        glColor3f(0.08f, 0.35f, 0.12f);
        for (float z = zMin; z <= zMax; z += 0.6f) {
            glPushMatrix();
            glTranslatef(x, 0.1f + height*0.5f, z);
            glScalef(thickness, height, 0.55f);
            glutSolidSphere(0.5, 12, 12);
            glPopMatrix();
        }
    };

    auto drawBush = [](float x, float z, float s)
    {
        glColor3f(0.10f, 0.40f, 0.16f);
        glPushMatrix();
        glTranslatef(x, 0.25f*s, z);
        glScalef(0.9f*s, 0.7f*s, 0.9f*s);
        glutSolidSphere(0.45, 14, 14);
        glPopMatrix();
    };

    /*auto drawFlowerClump = [&](float x, float z, int seed)
    {
        // cluster of 5–9 small blossoms with slight jitter
        int n = 5 + int(rand01(seed)*4.0f);
        for (int i=0;i<n;i++){
            float jx = (rand01(seed+i*7)-0.5f)*0.5f;
            float jz = (rand01(seed+i*11)-0.5f)*0.5f;
            float s  = 0.8f + 0.6f*rand01(seed+i*13);

            // stem
            glColor3f(0.16f,0.5f,0.2f);
            glPushMatrix();
            glTranslatef(x + jx, 0.0f, z + jz);
            glRotatef(-90,1,0,0);
            GLUquadric* q = gluNewQuadric();
            gluCylinder(q, 0.015*s, 0.015*s, 0.20f*s, 8, 1);
            gluDeleteQuadric(q);
            glPopMatrix();

            // blossom (3‑color palette)
            float p = rand01(seed+i*17);
            float r=0.95f,g=0.5f,b=0.8f;            // pink default
            if (p < 0.33f) { r=0.95f; g=0.85f; b=0.35f; } // yellow
            else if (p < 0.66f) { r=0.93f; g=0.25f; b=0.25f; } // red

            glColor3f(r,g,b);
            glPushMatrix();
            glTranslatef(x + jx, 0.22f*s, z + jz);
            glutSolidSphere(0.05f*s, 10, 10);
            glPopMatrix();
        }
    };

    auto drawStone = [](float x, float z, float w, float h)
    {
        glDisable(GL_LIGHTING);
        glColor3f(0.55f,0.55f,0.55f);
        glBegin(GL_QUADS);
        glVertex3f(x-w*0.5f, 0.0035f, z-h*0.5f);
        glVertex3f(x+w*0.5f, 0.0035f, z-h*0.5f);
        glVertex3f(x+w*0.5f, 0.0035f, z+h*0.5f);
        glVertex3f(x-w*0.5f, 0.0035f, z+h*0.5f);
        glEnd();
        glEnable(GL_LIGHTING);
    };

    auto drawGlassRailingWithPosts = [](float x, float zMin, float zMax, float height=0.55f)
    {
        glDisable(GL_LIGHTING);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        // panels
        glColor4f(0.7f, 0.9f, 1.0f, 0.25f);
        float panelHalf = 0.03f; // thickness
        glBegin(GL_QUADS);
        // face 1
        glVertex3f(x-panelHalf, 0.0f, zMin);
        glVertex3f(x-panelHalf, height, zMin);
        glVertex3f(x-panelHalf, height, zMax);
        glVertex3f(x-panelHalf, 0.0f, zMax);
        // face 2
        glVertex3f(x+panelHalf, 0.0f, zMin);
        glVertex3f(x+panelHalf, height, zMin);
        glVertex3f(x+panelHalf, height, zMax);
        glVertex3f(x+panelHalf, 0.0f, zMax);
        // top cap
        glVertex3f(x-panelHalf, height, zMin);
        glVertex3f(x+panelHalf, height, zMin);
        glVertex3f(x+panelHalf, height, zMax);
        glVertex3f(x-panelHalf, height, zMax);
        glEnd();

        // posts every ~6 units
        glDisable(GL_BLEND);
        glEnable(GL_LIGHTING);
        glColor3f(0.35f,0.35f,0.38f);
        for (float z=zMin; z<=zMax; z+=6.0f) {
            glPushMatrix();
            glTranslatef(x, 0.0f, z);
            glRotatef(-90,1,0,0);
            GLUquadric* q = gluNewQuadric();
            gluCylinder(q, 0.05f, 0.05f, height, 10, 1);
            gluDeleteQuadric(q);
            glPopMatrix();
        }
    };*/


    // ---- BAND POSITIONS (X) & COVERAGE (Z) ----
    // Adjust these if your scene differs.
    const float zMin = -50.0f, zMax = 50.0f;

    // LEFT side (negative X): between footpath (~-4.3) and buildings (~-7 to -8.5)
    float leftXMax = -4.7f;   // near footpath edge
    float leftXMin = -8.5f;   // nearer the buildings

    // RIGHT side (positive X)
    float rightXMin =  4.7f;  // near footpath edge
    float rightXMax =  8.5f;  // nearer the buildings

    // ---- DRAW LEFT GARDEN (horizontal along Z) ----
    drawGrassStrip(leftXMin, leftXMax, zMin, zMax);
    // hedge near buildings (deeper negative X)
    drawHedgeLine(leftXMin + 0.35f, zMin, zMax, 0.60f, 0.40f);

    // stones path meandering along Z near the footpath
    for (int i=0;i<18;i++){
        float t = i/17.0f;
        float zz = zMin + (zMax - zMin)*t;
        float wig = (std::sin(zz*0.08f)*0.25f);
        //drawStone(leftXMax - 0.40f + wig, zz, 0.45f, 0.28f);
    }

    // flower clumps scattered (denser near buildings side)
    for (int i=0;i<80;i++){
        float uz = rand01(1000+i);
        float ux = rand01(2000+i);
        float z  = zMin + uz*(zMax - zMin);
        float x  = leftXMin + ux*(leftXMax - leftXMin);
        // bias toward buildings
        x = 0.7f*x + 0.3f*(leftXMin + 0.1f);
        //drawFlowerClump(x, z, 3000+i);
        //if (i%7==0) drawBush(x+0.3f, z+0.5f, 0.9f);
    }

    // glass railing along footpath edge
    //drawGlassRailingWithPosts(leftXMax + 0.15f, zMin, zMax, 0.55f);

    // ---- DRAW RIGHT GARDEN (mirror) ----
    drawGrassStrip(rightXMin, rightXMax, zMin, zMax);
    drawHedgeLine(rightXMax - 0.35f, zMin, zMax, 0.60f, 0.40f);

    for (int i=0;i<18;i++){
        float t = i/17.0f;
        float zz = zMin + (zMax - zMin)*t;
        float wig = (std::sin(zz*0.08f+1.7f)*0.25f);
        //drawStone(rightXMin + 0.40f + wig, zz, 0.45f, 0.28f);
    }

    for (int i=0;i<80;i++){
        float uz = rand01(5000+i);
        float ux = rand01(6000+i);
        float z  = zMin + uz*(zMax - zMin);
        float x  = rightXMin + ux*(rightXMax - rightXMin);
        // bias toward buildings
        x = 0.7f*x + 0.3f*(rightXMax - 0.1f);
        //drawFlowerClump(x, z, 7000+i);
        if (i%7==1) drawBush(x-0.3f, z-0.4f, 0.9f);
    }

    //drawGlassRailingWithPosts(rightXMin - 0.15f, zMin, zMax, 0.55f);
}


static inline void getCameraPos(float &cx, float &cy, float &cz)
{
    float yawRad = deg2rad(g.camYaw);
    float pitchRad = deg2rad(g.camPitch);
    cx = g.camTarget[0] + g.camDist * std::cos(pitchRad) * std::cos(yawRad);
    cy = g.camTarget[1] + g.camDist * std::sin(pitchRad);
    cz = g.camTarget[2] + g.camDist * std::cos(pitchRad) * std::sin(yawRad);
}

// rotate a quad/fan so its +Z faces the camera (billboard)
static inline void faceCameraBillboard(float px, float py, float pz)
{
    float cx, cy, cz;
    getCameraPos(cx, cy, cz);
    float vx = cx - px, vy = cy - py, vz = cz - pz;
    float horiz = std::sqrt(vx * vx + vz * vz);
    float yawDeg = std::atan2(vx, vz) * 180.0f / PI;       // rotate around Y
    float pitchDeg = -std::atan2(vy, horiz) * 180.0f / PI; // rotate around X
    glRotatef(yawDeg, 0, 1, 0);
    glRotatef(pitchDeg, 1, 0, 0);
}

// ====== FOUR-FACE FACADE HELPERS (add below drawEmissiveWindows) ======
enum Face
{
    FRONT_Z_POS = 0,
    BACK_Z_NEG = 1,
    RIGHT_X_POS = 2,
    LEFT_X_NEG = 3
};

static inline void transformToFace(Face f, float w, float d)
{
    switch (f)
    {
    case FRONT_Z_POS:
        break;
    case BACK_Z_NEG:
        glRotatef(180.f, 0, 1, 0);
        break;
    case RIGHT_X_POS:
        glRotatef(-90.f, 0, 1, 0);
        glTranslatef(0, 0, -w * 0.5f + d * 0.5f);
        break;
    case LEFT_X_NEG:
        glRotatef(90.f, 0, 1, 0);
        glTranslatef(0, 0, -w * 0.5f + d * 0.5f);
        break;
    }
}

static void drawEmissiveWindowsFace(float w, float d, float h, float phase)
{
    if (!g.lightsOn)
        return;

    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE); // additive glow

    // Flicker animation
    float flick = 0.08f * std::sin(phase * 2.3f) + 0.08f * std::sin(phase * 1.7f + 1.2f);
    float a = 0.28f + flick; // alpha variation

    // Evening → off-white, Night → bright yellow
    if (g.currentMode == 4)
    {
        glColor4f(0.96f, 0.94f, 0.85f, a); // soft off-white glow
    }
    else if (g.currentMode == 5)
    {
        glColor4f(1.0f, 0.9f, 0.3f, a); // bright yellow glow
    }

    int cols = std::max(3, (int)std::floor(w * 1.2f));
    int rows = std::max(3, (int)std::floor(h * 0.9f));
    float marginX = 0.4f, marginY = 0.6f;

    for (int r = 0; r < rows; ++r)
    {
        float y = -h * 0.35f + marginY + r * ((h - 1.2f) / rows);
        if (y < -h * 0.1f)
            continue;

        for (int c = 0; c < cols; ++c)
        {
            if (((r + c) & 1) == 0)
            { // only half windows lit for variation
                float x = -w * 0.45f + marginX + c * ((w - 0.8f) / cols);
                glBegin(GL_QUADS);
                glVertex3f(x - 0.25f, y, d * 0.52f);
                glVertex3f(x + 0.25f, y, d * 0.52f);
                glVertex3f(x + 0.25f, y + 0.15f, d * 0.52f);
                glVertex3f(x - 0.25f, y + 0.15f, d * 0.52f);
                glEnd();
            }
        }
    }

    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LIGHTING);
}
// ---------- Night window reflection helper ----------
static void drawWindowNightHighlight(float x0, float y0, float x1, float y1, float d, float t)
{
    // A diagonal soft streak that slides slowly (fakes reflection)
    float sweep = 0.5f + 0.5f * std::sin(t * 0.6f + (x0 + x1) * 0.3f);
    float u = lerpf(-0.3f, 1.3f, sweep); // position across the pane
    // Build a diagonal quad across the window area
    float xm = lerpf(x0, x1, u);
    float ymin = y0, ymax = y1;

    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    // bright center, feathered sides
    glBegin(GL_QUADS);
    glColor4f(1.0f, 0.9f, 0.3f, 1.0f);
    glVertex3f(xm - 0.04f, ymin, d * 0.512f);
    glVertex3f(xm + 0.04f, ymin, d * 0.512f);
    glColor4f(1.0f, 0.9f, 0.3f, 0.00f);
    glVertex3f(xm + 0.20f, ymax, d * 0.512f);
    glVertex3f(xm - 0.20f, ymax, d * 0.512f);
    glEnd();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LIGHTING);
}

static void drawGlassWindowsFace(float w, float d, float h)
{
    glDisable(GL_LIGHTING);
    float alphaWin = (g.currentMode == 2) ? 0.45f : 0.8f;
    if (g.currentMode == 4 || g.currentMode == 5)
        alphaWin = 0.25f;
    glColor4f(0.20f, 0.35f, 0.55f, alphaWin);

    int cols = std::max(3, (int)std::floor(w * 1.2f));
    int rows = std::max(3, (int)std::floor(h * 0.9f));
    float marginX = 0.4f, marginY = 0.6f;

    for (int r = 0; r < rows; ++r)
    {
        float y = -h * 0.35f + marginY + r * ((h - 1.2f) / rows);
        if (y < -h * 0.1f)
            continue;
        for (int c = 0; c < cols; ++c)
        {
            float x = -w * 0.45f + marginX + c * ((w - 0.8f) / cols);
            // optional: make glass shinier at night
            if (g.currentMode == 5)
            {
                GLfloat ks[4] = {0.50f, 0.50f, 0.55f, 1.0f};
                glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, ks);
                glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 64.0f);
            }

            // glass pane
            glBegin(GL_QUADS);
            glVertex3f(x - 0.25f, y, 0.51f * d);
            glVertex3f(x + 0.25f, y, 0.51f * d);
            glVertex3f(x + 0.25f, y + 0.15f, 0.51f * d);
            glVertex3f(x - 0.25f, y + 0.15f, 0.51f * d);
            glEnd();
            // --- Night reflection streak (Mode 5) ---
            if (g.currentMode == 5)
            {
                float x0 = x - 0.25f, x1 = x + 0.25f;
                float y0 = y, y1 = y + 0.15f;
                drawWindowNightHighlight(x0, y0, x1, y1, d, g.timeSec);
            }

            // mullion
            glColor4f(0.12f, 0.17f, 0.22f, 0.5f);
            glBegin(GL_QUADS);
            glVertex3f(x - 0.26f, y, 0.512f * d);
            glVertex3f(x - 0.24f, y, 0.512f * d);
            glVertex3f(x - 0.24f, y + 0.15f, 0.512f * d);
            glVertex3f(x - 0.26f, y + 0.15f, 0.512f * d);
            glEnd();
            glColor4f(0.20f, 0.35f, 0.55f, alphaWin);
        }
    }
    glEnable(GL_LIGHTING);
}

static void drawEntranceFace(float w, float d, float h)
{
    glDisable(GL_LIGHTING);
    // steps
    glColor3f(0.18f, 0.18f, 0.18f);
    for (int i = 0; i < 3; ++i)
    {
        float t = 0.08f * i;
        glBegin(GL_QUADS);
        glVertex3f(-0.55f - t, -h * 0.5f + 0.02f * i, 0.505f * d + 0.001f);
        glVertex3f(0.55f + t, -h * 0.5f + 0.02f * i, 0.505f * d + 0.001f);
        glVertex3f(0.55f + t, -h * 0.5f + 0.08f + 0.02f * i, 0.505f * d + 0.001f);
        glVertex3f(-0.55f - t, -h * 0.5f + 0.08f + 0.02f * i, 0.505f * d + 0.001f);
        glEnd();
    }
    // door panel
    glColor3f(0.10f, 0.10f, 0.12f);
    glBegin(GL_QUADS);
    glVertex3f(-0.5f, -h * 0.5f, 0.51f * d);
    glVertex3f(0.5f, -h * 0.5f, 0.51f * d);
    glVertex3f(0.5f, -h * 0.2f, 0.51f * d);
    glVertex3f(-0.5f, -h * 0.2f, 0.51f * d);
    glEnd();
    // door glass strip
    glColor4f(0.25f, 0.4f, 0.6f, 0.55f);
    glBegin(GL_QUADS);
    glVertex3f(-0.42f, -h * 0.40f, 0.512f * d);
    glVertex3f(0.42f, -h * 0.40f, 0.512f * d);
    glVertex3f(0.42f, -h * 0.28f, 0.512f * d);
    glVertex3f(-0.42f, -h * 0.28f, 0.512f * d);
    glEnd();
    // frame
    glColor3f(0.22f, 0.22f, 0.24f);
    float fx0 = -0.52f, fx1 = 0.52f, fy0 = -h * 0.5f, fy1 = -h * 0.18f;
    glBegin(GL_QUADS); // left
    glVertex3f(fx0, fy0, 0.513f * d);
    glVertex3f(fx0 + 0.04f, fy0, 0.513f * d);
    glVertex3f(fx0 + 0.04f, fy1, 0.513f * d);
    glVertex3f(fx0, fy1, 0.513f * d);
    glEnd();
    glBegin(GL_QUADS); // right
    glVertex3f(fx1 - 0.04f, fy0, 0.513f * d);
    glVertex3f(fx1, fy0, 0.513f * d);
    glVertex3f(fx1, fy1, 0.513f * d);
    glVertex3f(fx1 - 0.04f, fy1, 0.513f * d);
    glEnd();
    glBegin(GL_QUADS); // top
    glVertex3f(fx0, fy1 - 0.04f, 0.513f * d);
    glVertex3f(fx1, fy1 - 0.04f, 0.513f * d);
    glVertex3f(fx1, fy1, 0.513f * d);
    glVertex3f(fx0, fy1, 0.513f * d);
    glEnd();
    // handle
    glColor3f(0.85f, 0.75f, 0.25f);
    glBegin(GL_QUADS);
    glVertex3f(0.32f, -h * 0.34f, 0.514f * d);
    glVertex3f(0.35f, -h * 0.34f, 0.514f * d);
    glVertex3f(0.35f, -h * 0.30f, 0.514f * d);
    glVertex3f(0.32f, -h * 0.30f, 0.514f * d);
    glEnd();
    // awning
    glColor3f(0.32f, 0.06f, 0.06f);
    glBegin(GL_QUADS);
    glVertex3f(-0.7f, -h * 0.18f, 0.50f * d);
    glVertex3f(0.7f, -h * 0.18f, 0.50f * d);
    glVertex3f(0.6f, -h * 0.12f, 0.63f * d);
    glVertex3f(-0.6f, -h * 0.12f, 0.63f * d);
    glEnd();
    glColor3f(0.20f, 0.04f, 0.04f);
    glBegin(GL_TRIANGLES); // left flap
    glVertex3f(-0.7f, -h * 0.18f, 0.50f * d);
    glVertex3f(-0.6f, -h * 0.12f, 0.63f * d);
    glVertex3f(-0.7f, -h * 0.12f, 0.63f * d);
    glEnd();
    glBegin(GL_TRIANGLES); // right flap
    glVertex3f(0.7f, -h * 0.18f, 0.50f * d);
    glVertex3f(0.7f, -h * 0.12f, 0.63f * d);
    glVertex3f(0.6f, -h * 0.12f, 0.63f * d);
    glEnd();
    glEnable(GL_LIGHTING);
}

static void drawFacade(Face f, float w, float d, float h)
{
    glPushMatrix();
    transformToFace(f, w, d);
    drawGlassWindowsFace(w, d, h);
    drawEntranceFace(w, d, h);
    drawEmissiveWindowsFace(w, d, h, g.timeSec);
    glPopMatrix();
}

// ====== END FOUR-FACE FACADE HELPERS ======

/*void drawBuildingFrontFaceWindowsAndDoor(float w, float d, float h) {
    glDisable(GL_LIGHTING);
    // translucent blue-ish windows on +Z face
    float alphaWin = (g.currentMode==2)?0.45f:0.8f;
    if (g.currentMode==4 || g.currentMode==5) alphaWin = 0.25f; // darker glass when lights are on
    glColor4f(0.20f,0.35f,0.55f, alphaWin);
    int cols = std::max(3, (int)std::floor(w*1.2f));
    int rows = std::max(3, (int)std::floor(h*0.9f));
    float marginX = 0.4f, marginY = 0.6f;
    for (int r=0; r<rows; ++r){
        float y = -h*0.35f + marginY + r*( (h-1.2f)/(rows) );
        if (y < -h*0.1f) continue;
        for (int c=0; c<cols; ++c){
            float x = -w*0.45f + marginX + c*( (w-0.8f)/cols );
            glBegin(GL_QUADS);
                glVertex3f(x-0.25f, y,      d*0.51f);
                glVertex3f(x+0.25f, y,      d*0.51f);
                glVertex3f(x+0.25f, y+0.15f,d*0.51f);
                glVertex3f(x-0.25f, y+0.15f,d*0.51f);
            glEnd();
        }
    }
    // Door at ground center
    glColor3f(0.12f,0.12f,0.15f);
    glBegin(GL_QUADS);
        glVertex3f(-0.5f, -h*0.5f, d*0.51f);
        glVertex3f( 0.5f, -h*0.5f, d*0.51f);
        glVertex3f( 0.5f, -h*0.2f, d*0.51f);
        glVertex3f(-0.5f, -h*0.2f, d*0.51f);
    glEnd();
    glEnable(GL_LIGHTING);

    // Evening/Night emissive overlay
    drawEmissiveWindows(w,d,h, g.timeSec);
}*/

void drawBuildingBlock(float x, float z, float w, float d, float h, float hue)
{
    glPushMatrix();
    glTranslatef(x, h * 0.5f, z);

    // Nicer material
    GLfloat kd[4], ks[4] = {0.18f, 0.18f, 0.18f, 1.f};
    GLfloat ka[4] = {0.07f, 0.07f, 0.08f, 1.f};
    float rr = 0.45f + 0.15f * std::sin(hue);
    float gg = 0.50f + 0.12f * std::sin(hue * 1.3f + 1.7f);
    float bb = 0.58f + 0.10f * std::cos(hue * 0.7f + 0.9f);
    kd[0] = rr;
    kd[1] = gg;
    kd[2] = bb;
    kd[3] = 1.f;

    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, ka);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, kd);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, ks);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 24.f);

    glColor3f(rr, gg, bb);
    drawUnitBox(w, h, d);

    // roof cap
    glColor3f(rr * 0.9f, gg * 0.9f, bb * 0.9f);
    glPushMatrix();
    glTranslatef(0, h * 0.52f, 0);
    drawUnitBox(w * 1.02f, 0.12f, d * 1.02f);
    glPopMatrix();

    // subtle horizontal bands front/back
    glDisable(GL_LIGHTING);
    glColor3f(0.16f, 0.2f, 0.25f);
    float rows = std::floor(h * 0.9f);
    for (int rIdx = 0; rIdx < (int)rows; rIdx += 2)
    {
        float y = -h * 0.45f + rIdx * (h / rows);
        glBegin(GL_QUADS);
        glVertex3f(-w * 0.48f, y, -d * 0.51f);
        glVertex3f(w * 0.48f, y, -d * 0.51f);
        glVertex3f(w * 0.48f, y + 0.08f, -d * 0.51f);
        glVertex3f(-w * 0.48f, y + 0.08f, -d * 0.51f);
        glEnd();
        glBegin(GL_QUADS);
        glVertex3f(-w * 0.48f, y, d * 0.51f);
        glVertex3f(w * 0.48f, y, d * 0.51f);
        glVertex3f(w * 0.48f, y + 0.08f, d * 0.51f);
        glVertex3f(-w * 0.48f, y + 0.08f, d * 0.51f);
        glEnd();
    }
    glEnable(GL_LIGHTING);

    // Facades on all sides
    drawFacade(FRONT_Z_POS, w, d, h); // +Z
    drawFacade(BACK_Z_NEG, w, d, h);  // -Z
    glPushMatrix();
    glRotatef(90.f, 0, 1, 0);
    drawFacade(FRONT_Z_POS, d, w, h);
    glPopMatrix(); // +X
    glPushMatrix();
    glRotatef(-90.f, 0, 1, 0);
    drawFacade(FRONT_Z_POS, d, w, h);
    glPopMatrix(); // -X

    glPopMatrix();
}
// ---------- Fairy lights helpers ----------
static void drawFairyBulb(float r, float gC, float b, float alpha)
{
    // small bulb + additive halo
    glColor3f(r, gC, b);
    drawSphere(0.05f, 8, 6);

    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glColor4f(r, gC, b, alpha);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(0, 0, 0.01f);
    for (int i = 0; i <= 18; ++i)
    {
        float a = i * (2.0f * PI / 18.0f);
        glVertex3f(std::cos(a) * 0.16f, std::sin(a) * 0.16f, 0.01f);
    }
    glEnd();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LIGHTING);
}

// Draw a sagging string of fairy lights between two anchors
static void drawFairyString(const float P0[3], const float P1[3], int bulbs = 18, float sag = 0.8f, float phase = 0.0f)
{
    // cable (thin dark line)
    glDisable(GL_LIGHTING);
    glColor3f(0.1f, 0.1f, 0.12f);
    glBegin(GL_LINE_STRIP);
    for (int i = 0; i <= 32; ++i)
    {
        float t = i / 32.0f;
        float x = lerpf(P0[0], P1[0], t);
        float z = lerpf(P0[2], P1[2], t);
        float y = lerpf(P0[1], P1[1], t);
        // simple catenary-style sag
        float w = (t - 0.5f);
        y -= sag * (1.0f - (w * w * 4.0f));
        glVertex3f(x, y, z);
    }
    glEnd();
    glEnable(GL_LIGHTING);

    // bulbs along the cable
    for (int i = 0; i <= bulbs; ++i)
    {
        float t = (bulbs == 0) ? 0.0f : (i / (float)bulbs);
        float x = lerpf(P0[0], P1[0], t);
        float z = lerpf(P0[2], P1[2], t);
        float y = lerpf(P0[1], P1[1], t);
        float w = (t - 0.5f);
        y -= sag * (1.0f - (w * w * 4.0f));

        glPushMatrix();
        glTranslatef(x, y, z);

        // alternating warm/cool bulbs & a tiny twinkle
        float tw = 0.6f + 0.4f * (0.5f + 0.5f * std::sin(phase * 6.0f + i * 1.3f));
        drawFairyBulb(1.0f, 0.9f, 0.3f, 0.55f * tw); // white

        glPopMatrix();
    }
}
void drawWetRoadSheen()
{
    if (g.currentMode != 5) return; // NIGHT
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);

    float flicker = 0.5f + 0.5f * std::sin(g.timeSec * 3.0f);
    glColor4f(0.6f, 0.7f, 0.9f, 0.05f * flicker);

    glBegin(GL_QUADS);
    glVertex3f(-50, 0.021f, -1.0f);
    glVertex3f( 50, 0.021f, -1.0f);
    glVertex3f( 50, 0.021f,  1.0f);
    glVertex3f(-50, 0.021f,  1.0f);
    glEnd();

    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
}

void drawBuildings()
{
    auto oneRow = [&](float baseX, float zStart, float zStep, int count, int seed)
    {
        float prevAnchor[3] = {0, 0, 0};
        bool havePrev = false;

        for (int i = 0; i < count; ++i)
        {
            float z = zStart + i * zStep;
            float w = 4.6f + ((i + seed) % 3) * 0.9f;
            float d = 5.2f + (i % 3) * 0.7f;
            float h = 5.4f + ((i + seed) % 4) * 1.6f;
            float hue = 0.5f + (i + seed) * 0.52f;

            // main mass
            drawBuildingBlock(baseX, z, w, d, h, hue);
            // --- Fairy lights across façades (evening & night) ---
            if ((g.currentMode >= 4) && g.lightsOn)
            {
                // anchor at each door awning height on +Z face
                float anchorY = h * 0.5f - h * 0.18f + 0.10f; // near awning top used in drawEntranceFace
                float anchor[3] = {baseX, anchorY, z + d * 0.52f + 0.06f};

                if (havePrev)
                {
                    float P0[3] = {prevAnchor[0], prevAnchor[1], prevAnchor[2]};
                    float P1[3] = {anchor[0], anchor[1], anchor[2]};
                    // small sag, number of bulbs derived from span
                    float span = std::fabs(P1[2] - P0[2]);
                    int bulbs = std::max(10, (int)std::floor(span * 0.4f));
                    drawFairyString(P0, P1, bulbs, 0.6f, g.timeSec);
                }
                // current becomes previous
                prevAnchor[0] = anchor[0];
                prevAnchor[1] = anchor[1];
                prevAnchor[2] = anchor[2];
                havePrev = true;
            }
            else
            {
                havePrev = false; // don’t string lights in daytime segments
            }
            // In drawBuildings(), after you draw window quads when mode == 4 (EVENING) or 5 (NIGHT):


            // Entrance spotlight for evening/night
            if (g.currentMode >= 4 && g.lightsOn)
            {
                glEnable(GL_LIGHT3);
                GLfloat pos[4] = {baseX, -0.2f + 1.1f, z + d * 0.52f + 0.05f, 1.f};
                GLfloat dir[3] = {0.f, -0.8f, 0.9f};
                GLfloat dif[4] = {0.9f, 0.85f, 0.7f, 1.f};
                GLfloat spc[4] = {0.4f, 0.4f, 0.35f, 1.f};
                GLfloat amb[4] = {0.02f, 0.02f, 0.02f, 1.f};
                glLightfv(GL_LIGHT3, GL_POSITION, pos);
                glLightfv(GL_LIGHT3, GL_SPOT_DIRECTION, dir);
                glLightf(GL_LIGHT3, GL_SPOT_CUTOFF, 28.f);
                glLightf(GL_LIGHT3, GL_SPOT_EXPONENT, 10.f);
                glLightfv(GL_LIGHT3, GL_DIFFUSE, dif);
                glLightfv(GL_LIGHT3, GL_SPECULAR, spc);
                glLightfv(GL_LIGHT3, GL_AMBIENT, amb);
                glLightf(GL_LIGHT3, GL_CONSTANT_ATTENUATION, 0.9f);
                glLightf(GL_LIGHT3, GL_LINEAR_ATTENUATION, 0.09f);
                glLightf(GL_LIGHT3, GL_QUADRATIC_ATTENUATION, 0.02f);
            }
            else
            {
                glDisable(GL_LIGHT3);
            }

            // --- facade lamps near the door (on the +Z face) ---
            glPushMatrix();
            glTranslatef(baseX, 0.0f, z);
            bool lampsOn = (g.currentMode >= 4);
            glPushMatrix();
            glTranslatef(-w * 0.35f, 1.05f, d * 0.52f + 0.02f);
            drawWallLamp(lampsOn);
            glPopMatrix();
            glPushMatrix();
            glTranslatef(w * 0.35f, 1.05f, d * 0.52f + 0.02f);
            drawWallLamp(lampsOn);
            glPopMatrix();
            glPopMatrix();

            // --- rooftop billboard on some buildings ---
            if ((i + seed) % 2 == 0)
            {
                glPushMatrix();
                glTranslatef(baseX, h + 0.05f, z + d * 0.15f);
                glRotatef(10.0f * ((i % 2) ? -1.0f : 1.0f), 0, 1, 0); // slight cant
                drawRooftopBillboard(std::max(2.8f, w * 0.9f), 0.9f + 0.2f * (i % 3), g.timeSec + i * 0.7f);
                glPopMatrix();
            }

            // --- rotating beacon on every 3rd building (looks great at night) ---
            if ((i % 3) == 1)
            {
                glPushMatrix();
                glTranslatef(baseX, h + 0.6f, z);
                drawRotatingBeacon(1.4f + 0.15f * (i % 2), g.timeSec + i * 0.6f);
                glPopMatrix();
            }
        }
    };

    // Two rows along sidewalks
    oneRow(-16.0f, -120.0f, 38.0f, 6, 1); // left
    oneRow(16.0f, -100.0f, 38.0f, 6, 2);  // right
}

void drawStreetLamps()
{
    for (int i = 0; i < 12; ++i)
    {
        float z = -120.0f + i * 24.0f;

        auto oneLamp = [&](float x, float zpos)
        {
            glColor3f(0.35f, 0.35f, 0.38f);
            glPushMatrix();
            glTranslatef(x, 0.0f, zpos);
            drawCylinderY(0.09f, 4.2f, 12);
            glTranslatef(0.0f, 4.2f, 0.0f);
            glRotatef(90, 0, 1, 0);
            drawCylinderY(0.06f, 1.2f, 10);
            glTranslatef(0.0f, -0.2f, 0.0f);

            // bulb
            glColor3f(0.85f, 0.85f, 0.85f);
            drawSphere(0.18f, 12, 10);

            if (g.currentMode == 5)
            {
                // glow near bulb (additive)
                glDisable(GL_LIGHTING);
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                float pulse = 0.5f + 0.5f * std::sin(g.timeSec * 3.0f + zpos * 0.1f);
                glColor4f(1.0f, 0.95f, 0.75f, 0.45f + 0.15f * pulse);
                glBegin(GL_TRIANGLE_FAN);
                glVertex3f(0, 0, 0.0f);
                for (int k = 0; k <= 24; ++k)
                {
                    float a = k * (2.0f * PI / 24.0f);
                    glVertex3f(std::cos(a) * 0.6f, std::sin(a) * 0.6f, 0.0f);
                }
                glEnd();

                // pool of light on road directly below
                glTranslatef(0.0f, -4.0f, 0.0f);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                glColor4f(1.0f, 0.95f, 0.75f, 0.18f);
                glBegin(GL_TRIANGLE_FAN);
                glVertex3f(0.0f, 0.01f, 0.0f);
                for (int k = 0; k <= 24; ++k)
                {
                    float a = k * (2.0f * PI / 24.0f);
                    glVertex3f(std::cos(a) * 1.9f, 0.01f, std::sin(a) * 1.6f);
                }
                glEnd();
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glEnable(GL_LIGHTING);
            }

            glPopMatrix();
        };

        oneLamp(-10.8f, z);
        oneLamp(10.8f, z + 12.0f);
    }
}

// ---------- small helpers ----------
void drawWheel(float tireRadius = 0.45f, float tireWidth = 0.25f)
{
    GLUquadric* quad = gluNewQuadric();
    glPushMatrix();
    glRotatef(90, 0, 1, 0);

    // Tire (dark rubber)
    glColor3f(0.15f, 0.15f, 0.15f);
    gluCylinder(quad, tireRadius, tireRadius, tireWidth, 24, 1);
    // faces
    gluDisk(quad, 0, tireRadius, 24, 1);
    glTranslatef(0, 0, tireWidth);
    gluDisk(quad, 0, tireRadius, 24, 1);
    glTranslatef(0, 0, -tireWidth);

    // Tread ridges (subtle)
    for (int i=0;i<12;i++){
        float a = i * (360.0f/12.0f);
        glPushMatrix();
        glRotatef(a, 0, 0, 1);
        glTranslatef(0, 0, tireWidth*0.5f);
        glScalef(tireRadius*0.06f, tireRadius*0.95f, 1.0f);
        glutSolidCube(0.15f);
        glPopMatrix();
    }

    // Rim (aluminum)
    glColor3f(0.92f, 0.92f, 0.92f);
    float rimR = tireRadius*0.65f;
    gluDisk(quad, 0, rimR, 12, 1);
    glTranslatef(0, 0, tireWidth);
    gluDisk(quad, 0, rimR, 12, 1);
    glTranslatef(0, 0, -tireWidth);

    // Spokes (simple)
    glDisable(GL_LIGHTING);
    glColor3f(0.8f,0.8f,0.8f);
    glBegin(GL_LINES);
    for (int i=0;i<6;i++){
        float ang = i * (3.1415926f/3.0f);
        glVertex2f( std::cos(ang)*rimR,  std::sin(ang)*rimR);
        glVertex2f(-std::cos(ang)*rimR, -std::sin(ang)*rimR);
    }
    glEnd();
    glEnable(GL_LIGHTING);

    glPopMatrix();
    gluDeleteQuadric(quad);
}


static inline void drawTintedWindows(float sx, float sy, float sz, float tintA)
{
    // a thin translucent box band as windows (front & sides)
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.15f, 0.22f, 0.30f, tintA);
    // front strip
    glBegin(GL_QUADS);
    glVertex3f(-sx * 0.45f, sy * 0.10f, sz * 0.501f);
    glVertex3f(sx * 0.45f, sy * 0.10f, sz * 0.501f);
    glVertex3f(sx * 0.45f, sy * 0.38f, sz * 0.501f);
    glVertex3f(-sx * 0.45f, sy * 0.38f, sz * 0.501f);
    glEnd();
    // rear strip
    glBegin(GL_QUADS);
    glVertex3f(-sx * 0.45f, sy * 0.10f, -sz * 0.501f);
    glVertex3f(sx * 0.45f, sy * 0.10f, -sz * 0.501f);
    glVertex3f(sx * 0.45f, sy * 0.38f, -sz * 0.501f);
    glVertex3f(-sx * 0.45f, sy * 0.38f, -sz * 0.501f);
    glEnd();
    // left
    glBegin(GL_QUADS);
    glVertex3f(-sx * 0.501f, sy * 0.10f, -sz * 0.45f);
    glVertex3f(-sx * 0.501f, sy * 0.10f, sz * 0.45f);
    glVertex3f(-sx * 0.501f, sy * 0.38f, sz * 0.45f);
    glVertex3f(-sx * 0.501f, sy * 0.38f, -sz * 0.45f);
    glEnd();
    // right
    glBegin(GL_QUADS);
    glVertex3f(sx * 0.501f, sy * 0.10f, -sz * 0.45f);
    glVertex3f(sx * 0.501f, sy * 0.10f, sz * 0.45f);
    glVertex3f(sx * 0.501f, sy * 0.38f, sz * 0.45f);
    glVertex3f(sx * 0.501f, sy * 0.38f, -sz * 0.45f);
    glEnd();

    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
}

// simple side stripe (e.g., taxi/police)
static inline void drawSideStripe(float sx, float sy, float sz, float r, float g, float b)
{
    glDisable(GL_LIGHTING);
    glColor3f(r, g, b);
    float y0 = sy * 0.02f, y1 = sy * 0.12f;
    // left
    glBegin(GL_QUADS);
    glVertex3f(-sx * 0.50f, y0, -sz * 0.65f);
    glVertex3f(-sx * 0.50f, y1, -sz * 0.65f);
    glVertex3f(-sx * 0.50f, y1, sz * 0.65f);
    glVertex3f(-sx * 0.50f, y0, sz * 0.65f);
    glEnd();
    // right
    glBegin(GL_QUADS);
    glVertex3f(sx * 0.50f, y0, -sz * 0.65f);
    glVertex3f(sx * 0.50f, y1, -sz * 0.65f);
    glVertex3f(sx * 0.50f, y1, sz * 0.65f);
    glVertex3f(sx * 0.50f, y0, sz * 0.65f);
    glEnd();
    glEnable(GL_LIGHTING);
}

// very light spec tweak for shiny roof/caps
static inline void pushShiny(float s = 50.0f)
{
    GLfloat sp[4] = {0.7f, 0.7f, 0.7f, 1.0f};
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, sp);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, s);
}
static inline void popShiny()
{
    GLfloat sp[4] = {0.25f, 0.25f, 0.25f, 1.0f};
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, sp);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 20.0f);
}

// ---------- the variants ----------

// Z-forward car model (compatible with existing drawCars rotations)
void drawCarModel(int type)
{
    pushShiny(40.0f);

    // Dimensions: length along Z, width along X, height along Y
    float bodyL=6.0f, bodyW=2.2f, bodyH=1.2f;
    float cabL =3.0f, cabW =2.0f, cabH =1.0f;
    float roofCurve = 0.35f;

    glColor3f(1.0f, 0.8f, 0.0f); // default sedan
    if (type == 2){ glColor3f(0.1f, 0.6f, 1.0f); bodyL=5.2f; bodyH=1.25f; cabL=2.6f; }
    if (type == 3){ glColor3f(0.9f, 0.1f, 0.2f); bodyL=6.6f; bodyW=2.4f; bodyH=1.35f; cabH=1.15f; }
    if (type == 4){ glColor3f(0.75f,0.75f,0.75f); bodyL=11.0f; bodyW=2.6f; bodyH=2.0f; cabL=4.0f; cabH=1.7f; roofCurve=0.2f; }

    // ----- Lower chassis (capsule-y) -----
    glPushMatrix();
    glTranslatef(0.0f, bodyH*0.5f, 0.0f);
    glScalef(bodyW, bodyH, bodyL);      // X=width, Y=height, Z=length
    glutSolidCube(1.0f);
    glPopMatrix();

    // Rounded hood (front along +Z)
    glPushMatrix();
    glTranslatef(0.0f, bodyH*0.80f,  bodyL*0.42f);
    glScalef(bodyW*0.95f, bodyH*0.55f, bodyL*0.35f);
    glutSolidSphere(0.5, 20, 20);
    glPopMatrix();

    // Rounded tail (rear along -Z)
    glPushMatrix();
    glTranslatef(0.0f, bodyH*0.70f, -bodyL*0.42f);
    glScalef(bodyW*0.90f, bodyH*0.50f, bodyL*0.30f);
    glutSolidSphere(0.5, 20, 20);
    glPopMatrix();

    // ----- Cabin + curved roof -----
    glPushMatrix();
    float roofY = bodyH + cabH*0.35f;
    glTranslatef(0.0f, roofY, 0.0f);

    // base cabin
    glColor3f(0.95f, 0.2f, 0.15f);
    glPushMatrix();
    glScalef(cabW*0.95f, cabH*0.75f, cabL);
    glutSolidCube(1.0f);
    glPopMatrix();

    // roof bubble
    glPushMatrix();
    glTranslatef(0.0f, cabH*0.35f, 0.0f);
    glScalef(cabW*0.9f, cabH*roofCurve, cabL*0.95f);
    glutSolidSphere(0.6, 20, 20);
    glPopMatrix();
    glPopMatrix();

    // ----- Glass -----
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.7f, 0.85f, 1.0f, 0.45f);

    // Windshield (front, slanted)
    glBegin(GL_QUADS);
    float wsZ0 =  bodyL*0.05f, wsZ1 = -bodyL*0.12f;  // slope
    float wsY0 =  bodyH*1.0f,  wsY1 =  bodyH*1.35f;
    float wsX  =  cabW*0.52f;
    glVertex3f( wsX, wsY0, wsZ0); glVertex3f( wsX, wsY1, wsZ1);
    glVertex3f(-wsX, wsY1, wsZ1); glVertex3f(-wsX, wsY0, wsZ0);
    glEnd();

    // Side windows (left/right)
    auto sideWindow = [&](float xSign){
        glBegin(GL_QUADS);
        glVertex3f(xSign*cabW*0.52f, bodyH*1.05f, -cabL*0.35f);
        glVertex3f(xSign*cabW*0.52f, bodyH*1.10f,  cabL*0.35f);
        glVertex3f(xSign*cabW*0.52f, bodyH*1.40f,  cabL*0.20f);
        glVertex3f(xSign*cabW*0.52f, bodyH*1.35f, -cabL*0.20f);
        glEnd();
    };
    sideWindow(+1.0f); sideWindow(-1.0f);

    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);

    // ----- Fenders (bulges over wheels) -----
    auto fender = [&](float x, float z){
        glPushMatrix();
        glTranslatef(x, bodyH*0.65f, z);
        glScalef(0.7f, 0.5f, 0.9f);
        glutSolidSphere(0.4, 16, 16);
        glPopMatrix();
    };
    float fw = bodyW*0.55f, fzFront =  bodyL*0.28f, fzRear = -bodyL*0.30f;
    fender( fw,  fzFront); fender(-fw,  fzFront);
    fender( fw,  fzRear ); fender(-fw,  fzRear );

    // ----- Wheels (front/back along Z) -----
    float wheelZFront  =  bodyL*0.30f;
    float wheelZBack   = -bodyL*0.30f;
    float wheelXOffset =  bodyW*0.55f;
    float wheelY       = 0.25f;

    glPushMatrix(); glTranslatef( wheelXOffset, wheelY, wheelZFront); drawWheel(0.5f, 0.3f); glPopMatrix();
    glPushMatrix(); glTranslatef(-wheelXOffset, wheelY, wheelZFront); drawWheel(0.5f, 0.3f); glPopMatrix();
    glPushMatrix(); glTranslatef( wheelXOffset, wheelY, wheelZBack ); drawWheel(0.5f, 0.3f); glPopMatrix();
    glPushMatrix(); glTranslatef(-wheelXOffset, wheelY, wheelZBack ); drawWheel(0.5f, 0.3f); glPopMatrix();

    popShiny();
}


void drawCarShadow(float x, float z, float scaleZ)
{
    glDisable(GL_LIGHTING);
    glColor4f(0.0f, 0.0f, 0.0f, 0.22f);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(x, 0.01f, z);
    for (int i = 0; i <= 24; ++i)
    {
        float a = i * (2.0f * PI / 24.0f);
        float rx = 1.3f, rz = scaleZ;
        glVertex3f(x + std::cos(a) * rx, 0.01f, z + std::sin(a) * rz);
    }
    glEnd();
    glEnable(GL_LIGHTING);
}

void drawPedShadow(float x, float z, float r)
{
    glDisable(GL_LIGHTING);
    glColor4f(0.0f, 0.0f, 0.0f, 0.22f);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(x, 0.01f, z);
    for (int i = 0; i <= 16; ++i)
    {
        float a = i * (2.0f * PI / 16.0f);
        glVertex3f(x + std::cos(a) * r, 0.01f, z + std::sin(a) * r);
    }
    glEnd();
    glEnable(GL_LIGHTING);
}

// Simple umbrella: disk canopy + small handle
void drawUmbrella()
{
    glDisable(GL_LIGHTING);
    glColor4f(0.12f, 0.35f, 0.75f, 0.6f);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(0, 0, 0);
    for (int i = 0; i <= 24; ++i)
    {
        float a = i * (2.0f * PI / 24.0f);
        glVertex3f(std::cos(a) * 0.7f, 0, std::sin(a) * 0.7f);
    }
    glEnd();
    glEnable(GL_LIGHTING);
    glColor3f(0.2f, 0.2f, 0.2f);
    glPushMatrix();
    glRotatef(-90, 1, 0, 0);
    drawCylinderY(0.03f, 0.8f, 8);
    glPopMatrix();
}

void drawHeadlightsForCar(const Vehicle &v)
{
    if (g.currentMode != 5)
        return;

    auto bulbGlow = [&](float x, float y, float z)
    {
        glDisable(GL_LIGHTING);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        glColor4f(1.0f, 0.98f, 0.85f, 0.75f);
        glBegin(GL_TRIANGLE_FAN);
        glVertex3f(x, y, z + 0.01f);
        for (int i = 0; i <= 24; ++i)
        {
            float a = i * (2.0f * PI / 24.0f);
            glVertex3f(x + std::cos(a) * 0.22f, y + std::sin(a) * 0.22f, z + 0.01f);
        }
        glEnd();
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glEnable(GL_LIGHTING);
    };

    float y = (v.type == 1) ? 0.85f : 0.55f;

    if (v.type == 0)
    { // sedan: two bulbs
        float hw = 0.7f, front = v.z + 2.4f;
        bulbGlow(v.x - hw, y, front);
        bulbGlow(v.x + hw, y, front);
    }
    else if (v.type == 1)
    { // bus: two larger bulbs further forward
        float hw = 0.95f, front = v.z + 5.7f;
        bulbGlow(v.x - hw, y, front);
        bulbGlow(v.x + hw, y, front);
    }
    else
    { // rickshaw: single center lamp
        float front = v.z + 1.6f;
        bulbGlow(v.x, y, front);
    }

    // simple ground beams
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    float L = (v.type == 1) ? 18.0f : (v.type == 0 ? 14.0f : 10.0f);
    float nearW = 0.5f, farW = (v.type == 1) ? 3.0f : (v.type == 0 ? 2.2f : 1.4f);
    int segs = 10;

    auto beam = [&](float bx, float bz)
    {
        glBegin(GL_TRIANGLE_STRIP);
        for (int s = 0; s <= segs; ++s)
        {
            float t = s / (float)segs;
            float z = bz + t * L;
            float w = lerpf(nearW, farW, t);
            float a = (1.0f - t) * 0.25f;
            glColor4f(1.0f, 0.98f, 0.85f, a);
            glVertex3f(bx - w * 0.5f, 0.02f, z);
            glVertex3f(bx + w * 0.5f, 0.02f, z);
        }
        glEnd();
    };

    if (v.type == 0)
    {
        beam(v.x - 0.7f, v.z + 2.4f);
        beam(v.x + 0.7f, v.z + 2.4f);
    }
    else if (v.type == 1)
    {
        beam(v.x - 0.95f, v.z + 5.7f);
        beam(v.x + 0.95f, v.z + 5.7f);
    }
    else
    {
        beam(v.x, v.z + 1.6f);
    }

    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LIGHTING);
}

void drawCars()
{
    float carShadowZ = (g.currentMode == 2) ? 1.2f : ((g.currentMode == 3) ? 2.1f : 1.6f);
    for (int i = 0; i < SceneState::kNumVehicles; ++i)
    {
        const Vehicle &v = g.vehicles[i];
        drawCarShadow(v.x, v.z, (v.type == 1) ? (carShadowZ + 0.6f) : carShadowZ);
        glPushMatrix();
        glTranslatef(v.x, 0.6f, v.z);
        drawCarModel(v.type);
        glPopMatrix();

        if (g.currentMode == 5)
            drawHeadlightsForCar(v);
    }
}

void drawPerson(float phase)
{
    float legSwing = std::sin(phase) * 25.0f;
    float armSwing = -legSwing * 0.9f;

    glColor3f(0.22f, 0.35f, 0.55f);
    glPushMatrix();
    drawUnitBox(0.45f, 0.9f, 0.30f);
    glTranslatef(0.0f, 0.9f, 0.0f);
    glColor3f(0.95f, 0.85f, 0.75f);
    drawSphere(0.22f, 12, 10);
    glPopMatrix();

    glColor3f(0.15f, 0.18f, 0.22f);
    glPushMatrix();
    glTranslatef(-0.15f, -0.45f, 0.0f);
    glRotatef(legSwing, 1, 0, 0);
    drawUnitBox(0.16f, 0.9f, 0.16f);
    glPopMatrix();
    glPushMatrix();
    glTranslatef(0.15f, -0.45f, 0.0f);
    glRotatef(-legSwing, 1, 0, 0);
    drawUnitBox(0.16f, 0.9f, 0.16f);
    glPopMatrix();

    glColor3f(0.22f, 0.35f, 0.55f);
    glPushMatrix();
    glTranslatef(-0.35f, 0.35f, 0.0f);
    glRotatef(armSwing, 1, 0, 0);
    drawUnitBox(0.12f, 0.8f, 0.12f);
    glPopMatrix();
    glPushMatrix();
    glTranslatef(0.35f, 0.35f, 0.0f);
    glRotatef(-armSwing, 1, 0, 0);
    drawUnitBox(0.12f, 0.8f, 0.12f);
    glPopMatrix();

}

void drawPedestrians()
{
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);

    float pedShadowR = (g.currentMode == 2) ? 0.25f : ((g.currentMode == 3) ? 0.40f : 0.35f);
    for (int i = 0; i < SceneState::kNumPedestrians; ++i)
    {
        // Night: fewer pedestrians (skip about half)
        if (g.currentMode == 5 && (i % 2) == 1)
            continue;

        const Pedestrian &p = g.peds[i];
        drawPedShadow(p.x, p.z, pedShadowR);
        glPushMatrix();
        glTranslatef(p.x, 0.9f, p.z);
        float phase = g.timeSec * 3.2f + i * 0.8f * ((p.side == 0) ? 1.0f : -1.0f); // slightly slower swing at night
        drawPerson(phase);

        // Umbrellas only at Noon
        if (g.currentMode == 2 && (i % 3) == 0)
        {
            glPushMatrix();
            glTranslatef(0.0f, 1.25f, 0.0f);
            drawUmbrella();
            glPopMatrix();
        }
        glPopMatrix();
    }
}

void drawSun()
{
    if (g.currentMode != 1 && g.currentMode != 2 && g.currentMode != 3)
        return;

    float elev, azim;
    if (g.currentMode == 2)
    {
        elev = deg2rad(70.0f);
        azim = 0.0f;
    }
    else if (g.currentMode == 3)
    {
        elev = deg2rad(40.0f);
        azim = deg2rad(25.0f);
    }
    else
    {
        float t = g.sunrisePhase;
        elev = deg2rad(lerpf(5.0f, 45.0f, t));
        azim = deg2rad(lerpf(-30.0f, 20.0f, t));
    }

    const float R = 140.0f;
    const float sx = g.camTarget[0] + R * std::cos(elev) * std::cos(azim);
    const float sz = g.camTarget[2] + R * std::cos(elev) * std::sin(azim);
    const float sy = g.camTarget[1] + R * std::sin(elev);

    // Draw
    glPushAttrib(GL_ENABLE_BIT);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE); // make sure disc/halo never disappears
    // depth: sky didn't write depth, but we ensure no accidental clipping
    glDisable(GL_DEPTH_TEST);

    glPushMatrix();
    glTranslatef(sx, sy, sz);

    // Billboarded halo
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    faceCameraBillboard(sx, sy, sz);
    float haloA = (g.currentMode == 2) ? 0.14f : 0.22f;
    float haloR = 6.5f;
    glColor4f(1.0f, 0.92f, 0.60f, haloA);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(0, 0, 0);
    for (int i = 0; i <= 40; ++i)
    {
        float a = i * (2.0f * PI / 40.0f);
        glVertex3f(std::cos(a) * haloR, std::sin(a) * haloR, 0);
    }
    glEnd();

    // Sun disc (slightly larger so it’s obvious)
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor3f(1.0f, (g.currentMode == 2) ? 0.97f : 0.92f, 0.58f);
    // sphere looks nice, and cull is off so it always shows
    glutSolidSphere(3.6f, 22, 18);

    glPopMatrix();
    glPopAttrib(); // restore lighting/cull/depth
}

void drawStars()
{
    if (!(g.currentMode == 4 || g.currentMode == 5))
        return;

    glDisable(GL_LIGHTING);
    glDepthMask(GL_FALSE);
    glPointSize(2.0f);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);

    glBegin(GL_POINTS);
    const float R = 155.0f;
    int idx = 0;
    for (int ring = 0; ring < 6; ++ring)
    {
        float v = (float)(ring + 2) / 10.0f; // avoid horizon ring
        float elev = v * (PI / 2.0f);
        float y = std::sin(elev) * R;
        float rr = std::cos(elev) * R;
        int count = 40 + ring * 10;
        for (int j = 0; j < count; ++j, ++idx)
        {
            float u = (j / (float)count) * 2.0f * PI + ring * 0.37f;
            float tw = 0.5f + 0.5f * std::sin(g.timeSec * 2.0f + (ring + j) * 0.7f);
            float a = 0.12f + 0.25f * tw * ((g.currentMode == 4) ? 0.6f : 1.0f); // dimmer in evening
            glColor4f(0.95f, 0.96f, 1.0f, a);
            glVertex3f(std::cos(u) * rr, y, std::sin(u) * rr);
        }
    }
    glEnd();

    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_TRUE);
    glEnable(GL_LIGHTING);
}

void drawMoonAndStars()
{
    if (!(g.currentMode == 5 || g.currentMode == 4))
        return;

    // Adjusted position for better visibility
    float elev = deg2rad(65.0f); // Increased elevation
    float azim = deg2rad(-25.0f); // Slightly adjusted azimuth
    float R = 160.0f; // Increased radius for better placement
    float mx = R * std::cos(elev) * std::cos(azim);
    float mz = R * std::cos(elev) * std::sin(azim);
    float my = R * std::sin(elev);

    glDisable(GL_LIGHTING);
    glPushMatrix();
    glTranslatef(mx, my, mz);

    // Enhanced halo (additive) — brighter and larger
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    float haloA = (g.currentMode == 4) ? 0.12f : 0.25f; // Brighter halo
    float haloR = (g.currentMode == 4) ? 4.0f : 5.0f;  // Larger halo
    glColor4f(0.95f, 0.98f, 1.0f, haloA);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(0, 0, 0);
    for (int i = 0; i <= 32; ++i)
    {
        float a = i * (2.0f * PI / 32.0f);
        glVertex3f(std::cos(a) * haloR, std::sin(a) * haloR, 0);
    }
    glEnd();

    // Enhanced Moon disc
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor3f(0.98f, 0.98f, 1.0f); // Brighter moon color
    drawSphere(3.0f, 24, 20); // Slightly larger moon

    // Crescent overlay (dark disc offset)
    float cresA = (g.currentMode == 4) ? 0.75f : 0.90f; // Adjusted transparency
    glColor4f(0.05f, 0.05f, 0.08f, cresA);
    glTranslatef(1.0f, 0.0f, 0.1f); // Adjusted offset for crescent
    drawSphere(3.0f, 24, 20);

    glDisable(GL_BLEND);
    glPopMatrix();
    glEnable(GL_LIGHTING);
}

// -------------------------- Shops/Malls (glow in Evening/Night) ----------
void drawGlowingSign(float w, float h, const float color[3])
{
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE); // additive
    glColor4f(color[0], color[1], color[2], 0.6f + 0.2f * std::sin(g.timeSec * 3.0f));
    glBegin(GL_QUADS);
    glVertex3f(-w * 0.5f, 0, 0.01f);
    glVertex3f(w * 0.5f, 0, 0.01f);
    glVertex3f(w * 0.5f, h, 0.01f);
    glVertex3f(-w * 0.5f, h, 0.01f);
    glEnd();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LIGHTING);
}

void drawMallsAndRestaurants()
{
    // Right side: mall block
    glPushMatrix();
    glTranslatef(13.5f, 2.2f, -50.0f);
    glColor3f(0.55f, 0.55f, 0.62f);
    drawUnitBox(5.0f, 4.4f, 6.0f);
    // signboard on +Z face
    glPushMatrix();
    glTranslatef(0.0f, 1.2f, 3.02f);
    const float mallColor[3] = {0.2f, 0.8f, 1.0f};
    if (g.lightsOn)
        drawGlowingSign(3.2f, 0.8f, mallColor);
    else
    {
        glDisable(GL_LIGHTING);
        glColor3f(0.2f, 0.8f, 1.0f);
        glBegin(GL_QUADS);
        glVertex3f(-1.6f, 0.0f, 0.01f);
        glVertex3f(1.6f, 0.0f, 0.01f);
        glVertex3f(1.6f, 0.8f, 0.01f);
        glVertex3f(-1.6f, 0.8f, 0.01f);
        glEnd();
        glEnable(GL_LIGHTING);
    }
    glPopMatrix();
    glPopMatrix();

    // Left side: restaurant
    glPushMatrix();
    glTranslatef(-13.5f, 1.5f, 50.0f);
    glColor3f(0.65f, 0.50f, 0.45f);
    drawUnitBox(4.5f, 3.0f, 5.0f);
    // canopy
    glColor3f(0.9f, 0.25f, 0.2f);
    glPushMatrix();
    glTranslatef(0.0f, 1.9f, 2.55f);
    drawUnitBox(3.8f, 0.15f, 1.0f);
    glPopMatrix();
    // signboard
    glPushMatrix();
    glTranslatef(0.0f, 1.2f, 2.55f);
    const float resColor[3] = {1.0f, 0.85f, 0.2f};
    if (g.lightsOn)
        drawGlowingSign(2.8f, 0.7f, resColor);
    else
    {
        glDisable(GL_LIGHTING);
        glColor3f(1.0f, 0.85f, 0.2f);
        glBegin(GL_QUADS);
        glVertex3f(-1.4f, 0.0f, 0.01f);
        glVertex3f(1.4f, 0.0f, 0.01f);
        glVertex3f(1.4f, 0.7f, 0.01f);
        glVertex3f(-1.4f, 0.7f, 0.01f);
        glEnd();
        glEnable(GL_LIGHTING);
    }
    glPopMatrix();
    glPopMatrix();
}
// Small warm wall lamp (sphere + additive halo). Draw at current transform origin.
void drawWallLamp(bool on)
{
    // lamp body
    glColor3f(0.85f, 0.85f, 0.85f);
    drawSphere(0.10f, 12, 10);

    // additive glow (only strong at evening/night)
    float a = on ? 0.65f : 0.18f;
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glColor4f(1.0f, 0.95f, 0.75f, a);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(0, 0, 0.01f);
    for (int i = 0; i <= 28; ++i)
    {
        float t = i * (2.0f * PI / 28.0f);
        glVertex3f(std::cos(t) * 0.35f, std::sin(t) * 0.35f, 0.01f);
    }
    glEnd();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LIGHTING);
}

// Simple rooftop billboard: posts + panel + additive glow
void drawRooftopBillboard(float panelW, float panelH, float glowPhase)
{
    float h = panelH, w = panelW;
    // posts
    glColor3f(0.30f, 0.30f, 0.34f);
    glPushMatrix();
    glTranslatef(-w * 0.35f, 0.0f, 0.0f);
    drawCylinderY(0.06f, 0.7f, 10);
    glPopMatrix();
    glPushMatrix();
    glTranslatef(w * 0.35f, 0.0f, 0.0f);
    drawCylinderY(0.06f, 0.7f, 10);
    glPopMatrix();

    // panel
    glDisable(GL_LIGHTING);
    glColor3f(0.05f, 0.05f, 0.07f);
    glBegin(GL_QUADS);
    glVertex3f(-w * 0.5f, 0.7f, 0.0f);
    glVertex3f(w * 0.5f, 0.7f, 0.0f);
    glVertex3f(w * 0.5f, 0.7f + h, 0.0f);
    glVertex3f(-w * 0.5f, 0.7f + h, 0.0f);
    glEnd();

    // glow bars (animated color)
    float r = 0.6f + 0.4f * 0.5f * (1.0f + std::sin(glowPhase * 1.7f));
    float gC = 0.6f + 0.4f * 0.5f * (1.0f + std::sin(glowPhase * 1.2f + 1.1f));
    float b = 0.6f + 0.4f * 0.5f * (1.0f + std::sin(glowPhase * 1.9f + 2.1f));
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glColor4f(r, gC, b, 0.65f);
    for (int i = 0; i < 3; ++i)
    {
        float y = 0.9f + i * (h / 3.0f);
        glBegin(GL_QUADS);
        glVertex3f(-w * 0.48f, y, 0.01f);
        glVertex3f(w * 0.48f, y, 0.01f);
        glVertex3f(w * 0.48f, y + 0.12f, 0.01f);
        glVertex3f(-w * 0.48f, y + 0.12f, 0.01f);
    }
    glEnd();

    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LIGHTING);
}

// Rotating beacon on rooftops (pulsing glow + thin rotating beams)
void drawRotatingBeacon(float radius, float pulseT)
{
    glPushMatrix();
    // base bulb
    glColor3f(0.9f, 0.9f, 1.0f);
    drawSphere(0.14f, 12, 10);

    // additive halo
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    float pulse = 0.55f + 0.45f * std::sin(pulseT * 3.0f);
    glColor4f(0.6f, 0.8f, 1.0f, 0.45f * pulse);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(0, 0, 0.0f);
    for (int i = 0; i <= 28; ++i)
    {
        float a = i * (2.0f * PI / 28.0f);
        glVertex3f(std::cos(a) * 0.45f, std::sin(a) * 0.45f, 0.0f);
    }
    glEnd();

    // four rotating thin quads (beams)
    glPushMatrix();
    glRotatef(pulseT * 120.0f, 0, 1, 0);
    for (int k = 0; k < 2; ++k)
    {
        glRotatef(90.0f, 0, 1, 0);
        glBegin(GL_QUADS);
        glColor4f(0.6f, 0.8f, 1.0f, 0.25f * pulse);
        glVertex3f(0.0f, 0.0f, 0.02f);
        glVertex3f(radius, 0.0f, 0.02f);
        glVertex3f(radius, 0.0f, -0.02f);
        glVertex3f(0.0f, 0.0f, -0.02f);
        glEnd();
    }
    glPopMatrix();

    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LIGHTING);
    glPopMatrix();
}

// -------------------------- Traffic lights (implemented) ----------
static void drawBulb(bool on, float r, float gC, float b, float baseAlpha)
{
    // bulb sphere
    glColor3f(r, gC, b);
    drawSphere(0.18f, 12, 10);

    // glow overlay
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    float a = baseAlpha * (on ? 1.0f : 0.15f);
    glColor4f(r, gC, b, a);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(0, 0, 0.01f);
    for (int i = 0; i <= 24; ++i)
    {
        float ang = i * (2.0f * PI / 24.0f);
        glVertex3f(std::cos(ang) * 0.45f, std::sin(ang) * 0.45f, 0.01f);
    }
    glEnd();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LIGHTING);
}

void drawTrafficLights()
{
    // ----------------- Determine state & countdown -----------------
    bool green = false, yellow = false, red = false;
    float secondsLeft = 0.0f;

    if (g.currentMode == 2)
    {
        // Use your noon traffic state machine as truth
        switch (g.trafficState)
        {
        case Flow:
            green = true;
            secondsLeft = std::max(0.0f, 10.0f - g.trafficTimer);
            break;
        case Build:
            yellow = true;
            secondsLeft = std::max(0.0f, 6.0f - g.trafficTimer);
            break;
        case Hold:
            red = true;
            secondsLeft = std::max(0.0f, 4.0f - g.trafficTimer);
            break;
        case Clear:
            green = true;
            secondsLeft = std::max(0.0f, 4.0f - g.trafficTimer);
            break;
        }
    }
    else
    {
        // Generic 12s cycle: G(0..7) , Y(7..9) , R(9..12)
        const float T = 12.0f;
        float t = std::fmod(g.timeSec, T);
        if (t < 7.0f)
        {
            green = true;
            secondsLeft = 7.0f - t;
        }
        else if (t < 9.0f)
        {
            yellow = true;
            secondsLeft = 9.0f - t;
        }
        else
        {
            red = true;
            secondsLeft = T - t;
        }
    }

    // Ped cross permission: pedestrians cross when cars are red
    bool pedWalk = red;

    // Blink factor in the last ~0.9s of any phase (soft pulse)
    float blink = (secondsLeft < 0.9f) ? (0.55f + 0.45f * std::fabs(std::sin(g.timeSec * 8.0f))) : 1.0f;

    // Base glow stronger in evening/night
    float baseAlpha = (g.currentMode >= 4) ? 0.90f : 0.40f;

    // ----------------- Local helpers (2D on the head face) -----------------
    auto drawSevenSegDigit = [&](int val, float x, float y, float s, const float col[3])
    {
        // 7 segments:  a,b,c,d,e,f,g  (top, top-right, bottom-right, bottom, bottom-left, top-left, middle)
        static const int SEG_MAP[10][7] = {
            {1, 1, 1, 1, 1, 1, 0}, // 0
            {0, 1, 1, 0, 0, 0, 0}, // 1
            {1, 1, 0, 1, 1, 0, 1}, // 2
            {1, 1, 1, 1, 0, 0, 1}, // 3
            {0, 1, 1, 0, 0, 1, 1}, // 4
            {1, 0, 1, 1, 0, 1, 1}, // 5
            {1, 0, 1, 1, 1, 1, 1}, // 6
            {1, 1, 1, 0, 0, 0, 0}, // 7
            {1, 1, 1, 1, 1, 1, 1}, // 8
            {1, 1, 1, 1, 0, 1, 1}  // 9
        };
        const float w = 0.20f * s, h = 0.35f * s, thick = 0.06f * s;
        glDisable(GL_LIGHTING);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        glColor4f(col[0], col[1], col[2], 0.75f);

        auto quad = [&](float x0, float y0, float x1, float y1)
        {
            glBegin(GL_QUADS);
            glVertex3f(x0, y0, 0.215f);
            glVertex3f(x1, y0, 0.215f);
            glVertex3f(x1, y1, 0.215f);
            glVertex3f(x0, y1, 0.215f);
            glEnd();
        };

        const int *seg = SEG_MAP[val % 10];

        // a (top)
        if (seg[0])
            quad(x - w, y + h, x + w, y + h + thick);
        // b (top-right)
        if (seg[1])
            quad(x + w, y, x + w + thick, y + h);
        // c (bottom-right)
        if (seg[2])
            quad(x + w, y - h, x + w + thick, y);
        // d (bottom)
        if (seg[3])
            quad(x - w, y - h - thick, x + w, y - h);
        // e (bottom-left)
        if (seg[4])
            quad(x - w - thick, y - h, x - w, y);
        // f (top-left)
        if (seg[5])
            quad(x - w - thick, y, x - w, y + h);
        // g (middle)
        if (seg[6])
            quad(x - w, y - thick * 0.5f, x + w, y + thick * 0.5f);

        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glEnable(GL_LIGHTING);
    };

    auto drawPedIcon = [&](bool walk)
    {
        // A tiny square module with an icon: green "walk" person or red "hand"
        glDisable(GL_LIGHTING);
        glColor3f(0.08f, 0.08f, 0.10f);
        glBegin(GL_QUADS); // module background
        glVertex3f(-0.25f, -0.25f, 0.21f);
        glVertex3f(0.25f, -0.25f, 0.21f);
        glVertex3f(0.25f, 0.25f, 0.21f);
        glVertex3f(-0.25f, 0.25f, 0.21f);
        glEnd();

        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        if (walk)
        {
            // green stick figure (head + body + legs + arms)
            glColor4f(0.2f, 1.0f, 0.2f, 0.9f);
            // head (circle)
            glBegin(GL_TRIANGLE_FAN);
            glVertex3f(0.0f, 0.10f, 0.22f);
            for (int i = 0; i <= 16; ++i)
            {
                float a = i * (2.0f * PI / 16.0f);
                glVertex3f(std::cos(a) * 0.06f, 0.10f + std::sin(a) * 0.06f, 0.22f);
            }
            glEnd();
            // torso
            glBegin(GL_QUADS);
            glVertex3f(-0.035f, 0.05f, 0.22f);
            glVertex3f(0.035f, 0.05f, 0.22f);
            glVertex3f(0.035f, -0.08f, 0.22f);
            glVertex3f(-0.035f, -0.08f, 0.22f);
            glEnd();
            // arms
            glBegin(GL_QUADS);
            glVertex3f(-0.14f, 0.03f, 0.22f);
            glVertex3f(-0.02f, 0.03f, 0.22f);
            glVertex3f(-0.02f, -0.00f, 0.22f);
            glVertex3f(-0.14f, -0.00f, 0.22f);
            glVertex3f(0.02f, 0.03f, 0.22f);
            glVertex3f(0.14f, 0.03f, 0.22f);
            glVertex3f(0.14f, -0.00f, 0.22f);
            glVertex3f(0.02f, -0.00f, 0.22f);
            glEnd();
            // legs
            glBegin(GL_QUADS);
            glVertex3f(-0.11f, -0.22f, 0.22f);
            glVertex3f(-0.03f, -0.22f, 0.22f);
            glVertex3f(-0.03f, -0.08f, 0.22f);
            glVertex3f(-0.11f, -0.08f, 0.22f);
            glVertex3f(0.03f, -0.22f, 0.22f);
            glVertex3f(0.11f, -0.22f, 0.22f);
            glVertex3f(0.11f, -0.08f, 0.22f);
            glVertex3f(0.03f, -0.08f, 0.22f);
            glEnd();
        }
        else
        {
            // red hand (stop)
            glColor4f(1.0f, 0.25f, 0.25f, 0.95f);
            glBegin(GL_QUADS);
            // palm
            glVertex3f(-0.10f, -0.15f, 0.22f);
            glVertex3f(0.10f, -0.15f, 0.22f);
            glVertex3f(0.10f, 0.10f, 0.22f);
            glVertex3f(-0.10f, 0.10f, 0.22f);
            // thumb
            glVertex3f(0.10f, -0.05f, 0.22f);
            glVertex3f(0.18f, -0.05f, 0.22f);
            glVertex3f(0.18f, 0.06f, 0.22f);
            glVertex3f(0.10f, 0.06f, 0.22f);
            glEnd();
            // fingers (vertical bars)
            glBegin(GL_QUADS);
            float x0 = -0.09f;
            for (int k = 0; k < 4; ++k, x0 += 0.06f)
            {
                glVertex3f(x0, 0.25f, 0.22f);
                glVertex3f(x0 + 0.04f, 0.25f, 0.22f);
                glVertex3f(x0 + 0.04f, 0.10f, 0.22f);
                glVertex3f(x0, 0.10f, 0.22f);
            }
            glEnd();
        }
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glEnable(GL_LIGHTING);
    };

    // ----------------- Colors for bulbs & glow -----------------
    float cRed[3] = {1.0f, 0.25f, 0.25f};
    float cYellow[3] = {1.0f, 0.85f, 0.25f};
    float cGreen[3] = {0.25f, 1.00f, 0.25f};

    // ----------------- Pole assembler -----------------

    // ----------------- Pole assembler -----------------
auto pole = [&](float x, float z, float yawDeg)
{
    glPushMatrix();
    glTranslatef(x, 0.0f, z);

    // Shorter pole (2.6 instead of 4.0)
    glColor3f(0.25f, 0.25f, 0.25f);
    drawCylinderY(0.10f, 2.6f, 12);

    // Arm + Head lower (2.3 instead of 3.8)
    glPushMatrix();
    glTranslatef(0.0f, 2.3f, 0.0f);
    glRotatef(yawDeg, 0, 1, 0);
    drawCylinderY(0.06f, 1.0f, 10);

    // Head housing facing the street
    glTranslatef(0.0f, -0.2f, 1.0f);
    glRotatef(-90, 1, 0, 0);
    glColor3f(0.16f, 0.16f, 0.18f);
    drawUnitBox(0.55f, 1.4f, 0.30f);

    // Bulbs (closer together for compact head)
    float a = baseAlpha;
    float redA    = a * (red    ? blink : 0.15f);
    float yellowA = a * (yellow ? blink*0.9f : 0.15f);
    float greenA  = a * (green  ? blink : 0.15f);

    glPushMatrix();
    glTranslatef(0.0f, 0.40f, 0.20f);
    drawBulb(red, 1.0f, 0.2f, 0.2f, redA);
    glPopMatrix();

    glPushMatrix();
    glTranslatef(0.0f, -0.05f, 0.20f);
    drawBulb(yellow, 1.0f, 0.8f, 0.2f, yellowA);
    glPopMatrix();

    glPushMatrix();
    glTranslatef(0.0f, -0.50f, 0.20f);
    drawBulb(green, 0.2f, 1.0f, 0.2f, greenA);
    glPopMatrix();

    // Countdown
    int showVal = (int)std::ceil(secondsLeft);
    if (showVal > 9) showVal = 9;
    glPushMatrix();
    glTranslatef(0.38f, -0.05f, 0.0f);
    float col[3] = {0.85f, 0.95f, 1.0f};
    drawSevenSegDigit(showVal, 0.0f, 0.0f, 0.8f, col);
    glPopMatrix();

    // Pedestrian signal
    glPushMatrix();
    glTranslatef(-0.38f, -0.05f, 0.0f);
    drawPedIcon(pedWalk);
    glPopMatrix();

    glPopMatrix(); // arm+head

    // Ground glow stays the same
    // ...
    glPopMatrix(); // pole
};

    // Place two poles facing traffic at the central intersection (z≈0)
    pole(-8.7f, -1.0f, 90.0f); // left sidewalk, facing across
    pole(8.7f, 1.0f, -90.0f);  // right sidewalk
}

void drawAfternoonDismissal()
{
    if (g.currentMode != 3)
        return;

    const int N = 12;
    for (int i = 0; i < N; ++i)
    {
        float s = std::fmod(g.afternoonTimer * 0.25f + i * 0.08f, 1.0f); // 0..1
        float x, z;
        float zStart = -6.0f + (i % 6) * 2.4f;

        if (s < 0.35f)
        {
            float t = s / 0.35f;
            x = lerpf(-22.0f, -12.0f, t);
            z = zStart;
        }
        else if (s < 0.65f)
        {
            float t = (s - 0.35f) / 0.30f;
            x = -12.0f + 0.2f * std::sin((i + 1) * 3.1f + t * 6.28f) * 0.1f;
            z = lerpf(zStart, 0.0f, t * 0.3f);
        }
        else if (s < 0.85f)
        {
            float t = (s - 0.65f) / 0.20f;
            x = lerpf(-9.0f, 9.0f, t);
            z = 0.0f;
        }
        else
        {
            float t = (s - 0.85f) / 0.15f;
            x = lerpf(9.0f, 12.0f, t);
            z = lerpf(0.0f, (i % 2 ? 6.0f : -6.0f), t);
        }

        drawPedShadow(x, z, 0.40f);
        glPushMatrix();
        glTranslatef(x, 0.9f, z);
        drawPerson(g.timeSec * 4.0f + i * 0.3f);
        glPopMatrix();
    }
}

void drawFoodStalls()
{
    if (g.currentMode != 3)
        return;

    auto stall = [](float x, float z)
    {
        glPushMatrix();
        glTranslatef(x, 0.0f, z);
        // counter
        glColor3f(0.55f, 0.30f, 0.18f);
        glPushMatrix();
        glTranslatef(0.0f, 0.5f, 0.0f);
        drawUnitBox(2.2f, 1.0f, 1.0f);
        glPopMatrix();
        // canopy
        glColor3f(0.85f, 0.20f, 0.25f);
        glPushMatrix();
        glTranslatef(0.0f, 1.3f, 0.0f);
        drawUnitBox(2.6f, 0.12f, 1.4f);
        glPopMatrix();
        // posts
        glColor3f(0.35f, 0.22f, 0.18f);
        glPushMatrix();
        glTranslatef(-1.2f, 0.0f, -0.6f);
        drawCylinderY(0.05f, 1.3f, 8);
        glPopMatrix();
        glPushMatrix();
        glTranslatef(1.2f, 0.0f, -0.6f);
        drawCylinderY(0.05f, 1.3f, 8);
        glPopMatrix();
        glPushMatrix();
        glTranslatef(-1.2f, 0.0f, 0.6f);
        drawCylinderY(0.05f, 1.3f, 8);
        glPopMatrix();
        glPushMatrix();
        glTranslatef(1.2f, 0.0f, 0.6f);
        drawCylinderY(0.05f, 1.3f, 8);
        glPopMatrix();
        glPopMatrix();
    };

    stall(10.5f, -30.0f); // right sidewalk
    stall(-10.5f, 30.0f); // left sidewalk

    // Crowds around stalls
    for (int i = 0; i < 6; ++i)
    {
        // right cluster
        drawPedShadow(10.5f + std::cos(i) * 1.8f, -30.0f + std::sin(i) * 1.3f, 0.40f);
        glPushMatrix();
        glTranslatef(10.5f + std::cos(i) * 1.8f, 0.9f, -30.0f + std::sin(i) * 1.3f);
        drawPerson(g.timeSec * 2.5f + i * 0.6f);
        glPopMatrix();

        // left cluster
        drawPedShadow(-10.5f + std::cos(i + 0.5f) * 1.8f, 30.0f + std::sin(i + 0.5f) * 1.3f, 0.40f);
        glPushMatrix();
        glTranslatef(-10.5f + std::cos(i + 0.5f) * 1.8f, 0.9f, 30.0f + std::sin(i + 0.5f) * 1.3f);
        drawPerson(g.timeSec * 2.5f + (i + 3) * 0.6f);
        glPopMatrix();
    }
}

void drawSchool()
{
    // Yard (left)
    glColor3f(0.38f, 0.55f, 0.30f);
    glBegin(GL_QUADS);
    glVertex3f(-25.0f, 0.01f, -8.0f);
    glVertex3f(-17.0f, 0.01f, -8.0f);
    glVertex3f(-17.0f, 0.01f, 8.0f);
    glVertex3f(-25.0f, 0.01f, 8.0f);
    glEnd();

    // Fence posts
    glColor3f(0.65f, 0.60f, 0.50f);
    for (int i = 0; i <= 8; ++i)
    {
        float z = -8.0f + i * 2.0f;
        glPushMatrix();
        glTranslatef(-25.0f, 0.0f, z);
        drawCylinderY(0.06f, 1.0f, 10);
        glPopMatrix();
        glPushMatrix();
        glTranslatef(-17.0f, 0.0f, z);
        drawCylinderY(0.06f, 1.0f, 10);
        glPopMatrix();
    }

    // School block
    glPushMatrix();
    glTranslatef(-26.5f, 2.2f, 0.0f);
    glColor3f(0.72f, 0.45f, 0.45f);
    drawUnitBox(3.0f, 4.4f, 8.0f);
    glPopMatrix();

    if (g.currentMode == 1)
    {
        // Morning assembly crowd
        for (int r = 0; r < 3; ++r)
        {
            for (int c = 0; c < 6; ++c)
            {
                glPushMatrix();
                glTranslatef(-22.0f + c * 0.8f, 0.9f, -6.5f + r * 2.2f);
                float phase = g.timeSec * 3.0f + (r * 6 + c) * 0.2f;
                drawPerson(phase * 0.2f); // subtle sway
                glPopMatrix();
            }
        }
    }
    else if (g.currentMode == 2)
    {
        // Noon: students inside silhouettes + tinted glass handled in buildings
        glDisable(GL_LIGHTING);
        glColor4f(0.20f, 0.35f, 0.55f, 0.45f);
        glBegin(GL_QUADS);
        glVertex3f(-26.5f + 1.6f, 1.5f, 8.0f * 0.51f - 0.01f);
        glVertex3f(-26.5f + 1.6f, 3.6f, 8.0f * 0.51f - 0.01f);
        glVertex3f(-26.5f + 0.4f, 3.6f, 8.0f * 0.51f - 0.01f);
        glVertex3f(-26.5f + 0.4f, 1.5f, 8.0f * 0.51f - 0.01f);
        glEnd();
        glEnable(GL_LIGHTING);

        for (int r = 0; r < 2; ++r)
        {
            for (int c = 0; c < 3; ++c)
            {
                glPushMatrix();
                glTranslatef(-26.0f + c * 0.35f, 1.6f + r * 0.5f, 3.7f);
                glScalef(0.7f, 0.7f, 0.7f);
                drawPerson(0.0f);
                glPopMatrix();
            }
        }
    }
    else if (g.currentMode == 3)
    {
        // Afternoon dismissal wave
        drawAfternoonDismissal();
    }
}
// Big ground base under everything (slight radial tint so it isn't flat)
void drawZebraCrossing(float zPos)
{
    const float stripeW = 0.6f;   // width of each stripe
    const float stripeH = 4.0f;   // length
    const int count = 6;          // number of stripes

    glDisable(GL_LIGHTING);
    glBegin(GL_QUADS);
    for (int i = 0; i < count; ++i)
    {
        float x0 = -3.0f + i * (stripeW * 2.0f);
        float x1 = x0 + stripeW;
        glColor3f(1.0f, 1.0f, 1.0f); // bright white
        glVertex3f(x0, 0.01f, zPos);
        glVertex3f(x1, 0.01f, zPos);
        glVertex3f(x1, 0.01f, zPos + stripeH);
        glVertex3f(x0, 0.01f, zPos + stripeH);
    }
    glEnd();
    glEnable(GL_LIGHTING);
}
void drawLaneLines()
{
    glDisable(GL_LIGHTING);

    // White dashed line in the middle
    glColor3f(1.0f, 1.0f, 1.0f);
    glLineWidth(3.0f);
    glBegin(GL_LINES);
    for (float z = -180.0f; z < 180.0f; z += 12.0f)
    {
        glVertex3f(0.0f, 0.01f, z);
        glVertex3f(0.0f, 0.01f, z + 6.0f); // dash
    }
    glEnd();

    // Solid yellow borders (left/right edges)
    glColor3f(1.0f, 0.85f, 0.0f); // strong yellow
    glLineWidth(4.0f);
    glBegin(GL_LINES);
    glVertex3f(-6.0f, 0.01f, -200.0f);
    glVertex3f(-6.0f, 0.01f,  200.0f);
    glVertex3f( 6.0f, 0.01f, -200.0f);
    glVertex3f( 6.0f, 0.01f,  200.0f);
    glEnd();

    glEnable(GL_LIGHTING);
}

void drawGroundBase()
{
    glDisable(GL_LIGHTING);
    glBegin(GL_QUADS);

    // Uniform ash-black near road
    glColor3f(0.05f, 0.05f, 0.05f);  glVertex3f(-200.0f, 0.0f, -200.0f);
    glColor3f(0.05f, 0.05f, 0.05f);  glVertex3f( 200.0f, 0.0f, -200.0f);

    // Keep slight fade in distance (optional)
    glColor3f(0.08f, 0.08f, 0.08f);  glVertex3f( 200.0f, 0.0f,  200.0f);
    glColor3f(0.08f, 0.08f, 0.08f);  glVertex3f(-200.0f, 0.0f,  200.0f);

    glEnd();
    glEnable(GL_LIGHTING);
}

// Simple kiosk/food stall with canopy and evening glow
static void drawFoodStall(float x, float z, bool lightsOn)
{
    glPushMatrix();
    glTranslatef(x, 0.0f, z);

    // counter
    glColor3f(0.45f, 0.18f, 0.12f);
    glPushMatrix();
    glTranslatef(0, 0.45f, 0);
    glScalef(1.8f, 0.9f, 1.0f);
    glutSolidCube(1.0f);
    glPopMatrix();

    // posts
    glColor3f(0.25f,0.25f,0.28f);
    GLUquadric* q = gluNewQuadric();
    auto post=[&](float sx,float sz){ glPushMatrix(); glTranslatef(sx,0,sz); glRotatef(-90,1,0,0); gluCylinder(q,0.05,0.05,1.9,10,1); glPopMatrix(); };
    post( 0.85f, 0.45f); post(-0.85f, 0.45f); post( 0.85f,-0.45f); post(-0.85f,-0.45f);

    // canopy
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.95f, 0.25f, 0.20f, 0.85f);
    glBegin(GL_QUADS);
    glVertex3f(-1.0f, 1.9f, -0.6f);
    glVertex3f( 1.0f, 1.9f, -0.6f);
    glVertex3f( 1.2f, 2.1f,  0.6f);
    glVertex3f(-1.2f, 2.1f,  0.6f);
    glEnd();

    // small glow at evening/night
    if (lightsOn) {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        glColor4f(1.0f, 0.9f, 0.6f, 0.08f);
        glBegin(GL_QUADS);
        glVertex3f(-1.3f, 2.05f, -0.7f);
        glVertex3f( 1.3f, 2.05f, -0.7f);
        glVertex3f( 1.5f, 2.30f,  0.7f);
        glVertex3f(-1.5f, 2.30f,  0.7f);
        glEnd();
    }
    glDisable(GL_BLEND); glEnable(GL_LIGHTING);
    gluDeleteQuadric(q);
    glPopMatrix();
}

static void drawBench(float x, float z)
{
    glPushMatrix(); glTranslatef(x,0.0f,z);
    // legs
    glColor3f(0.20f,0.20f,0.22f);
    GLUquadric* q = gluNewQuadric();
    auto leg=[&](float sx){ glPushMatrix(); glTranslatef(sx,0,0); glRotatef(-90,1,0,0); gluCylinder(q,0.04,0.04,0.45,8,1); glPopMatrix(); };
    leg(-0.5f); leg(0.5f);
    // seat
    glColor3f(0.45f,0.28f,0.15f);
    glPushMatrix(); glTranslatef(0,0.5f,0); glScalef(1.2f,0.1f,0.4f); glutSolidCube(1.0f); glPopMatrix();
    // back
    glPushMatrix(); glTranslatef(0,0.8f,-0.15f); glScalef(1.2f,0.4f,0.08f); glutSolidCube(1.0f); glPopMatrix();
    gluDeleteQuadric(q);
    glPopMatrix();
}

static void drawPond(float x, float z, float rx, float rz)
{
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.25f,0.5f,0.8f,0.65f);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(x, 0.002f, z);
    for (int i=0;i<=48;i++){
        float a = i* (3.1415926f*2.0f/48.0f);
        glVertex3f(x + std::cos(a)*rx, 0.002f, z + std::sin(a)*rz);
    }
    glEnd();
    glDisable(GL_BLEND); glEnable(GL_LIGHTING);
}

static void drawTreeSimple(float x, float z, float s=1.0f)
{
    GLUquadric* q = gluNewQuadric();
    glPushMatrix(); glTranslatef(x,0,z);
    // trunk
    glColor3f(0.35f,0.22f,0.10f);
    glPushMatrix(); glRotatef(-90,1,0,0); gluCylinder(q,0.08f*s,0.08f*s,1.2f*s,10,1); glPopMatrix();
    // crown
    glColor3f(0.12f,0.45f,0.18f);
    glTranslatef(0,1.35f*s,0); glutSolidSphere(0.55f*s,16,16);
    glPopMatrix();
    gluDeleteQuadric(q);
}

static void drawCurvyPath(float xMin, float xMax, float zMin, float zMax, float wobblePhase)
{
    // thin light path ribbon that meanders along Z
    glDisable(GL_LIGHTING);
    glColor3f(0.78f,0.78f,0.78f);
    glBegin(GL_QUAD_STRIP);
    float width = 0.6f;
    for (float z=zMin; z<=zMax; z+=2.0f){
        float t = (z - zMin) / std::max(0.001f, (zMax - zMin));
        float cx = (xMin + xMax)*0.5f + std::sin(z*0.08f + wobblePhase)*0.8f;
        glVertex3f(cx - width*0.5f, 0.003f, z);
        glVertex3f(cx + width*0.5f, 0.003f, z);
    }
    glEnd();
    glEnable(GL_LIGHTING);
}

void drawBackParksAndStalls()
{
    const float zMin = -90.0f, zMax =  90.0f;
    const float LxMin = -18.0f, LxMax = -9.0f;
    const float RxMin =  9.0f,  RxMax = 18.0f;

    auto drawParkStrip = [&](float xMin, float xMax, float sideSign)
    {
        // Grass
        glDisable(GL_LIGHTING);
        glBegin(GL_QUADS);
        glColor3f(0.12f,0.42f,0.17f);
        glVertex3f(xMin, 0.001f, zMin); glVertex3f(xMax, 0.001f, zMin);
        glVertex3f(xMax, 0.001f, zMax); glVertex3f(xMin, 0.001f, zMax);
        glEnd();
        glEnable(GL_LIGHTING);

        // Path
        drawCurvyPath(xMin, xMax, zMin, zMax, (sideSign>0? 1.3f : 0.2f) + 0.5f*std::sin(g.timeSec*0.2f));

        // Trees
        for (int i=0;i<36;i++){
            float t = i/35.0f;
            float z = zMin + t*(zMax - zMin);
            float x = (xMin + xMax)*0.5f + std::sin(z*0.12f + i*0.7f)*0.9f;
            drawTreeSimple(x, z, 1.0f + 0.3f*std::sin(i*1.1f));
            if (i%4==0) drawTreeSimple(x + sideSign*1.2f, z+0.9f, 0.75f);
        }

        // Benches
        for (int i=0;i<10;i++){
            float t = (i+0.5f)/10.0f;
            float z = zMin + t*(zMax - zMin);
            float x = (xMin + xMax)*0.5f + std::sin(z*0.08f + 0.7f)*0.9f + sideSign*1.0f;
            drawBench(x, z);
        }

        // Pond + small playground
        drawPond((xMin+xMax)*0.5f + sideSign*1.3f, 10.0f, 2.2f, 1.4f);
        glPushMatrix();
        glTranslatef((xMin+xMax)*0.5f - sideSign*1.8f, 0.25f, -15.0f);
        glColor3f(0.85f,0.55f,0.15f);
        glScalef(2.0f,0.5f,1.0f);
        glutSolidCube(1.0f);
        glPopMatrix();

        // --- Mode-based settings ---
        int crowdPerStall = 0;
        bool lights = false;
        switch (g.currentMode) {
            case 3: // Afternoon
                crowdPerStall = 5; lights = true; break;
            case 4: // Evening
                crowdPerStall = 3; lights = true; break;
            case 5: // Night
                crowdPerStall = 1; lights = true; break;
            default: // Morning/Noon
                crowdPerStall = 0; lights = false; break;
        }

        // Food stalls
        for (int k=0;k<6;k++){
            float z = -75.0f + k*25.0f;
            float x = (sideSign<0) ? (xMax - 0.8f) : (xMin + 0.8f);
            drawFoodStall(x, z, lights);

            // Crowd around stalls
            for (int j=0;j<crowdPerStall; j++){
                glPushMatrix();
                glTranslatef((sideSign<0? xMax : xMin) + sideSign*(0.6f + 0.25f*j), 0.0f, z + (j-1.5f)*0.4f);
                drawPerson(g.timeSec*1.5f + 0.3f*j + 0.21f*k);
                glPopMatrix();
            }
        }

        // Extra park visitors (scatter in Afternoon/Evening)
        if (g.currentMode == 3 || g.currentMode == 4){
            int extras = (g.currentMode == 3) ? 12 : 6;
            for (int e=0; e<extras; e++){
                float randX = xMin + ((float)rand()/RAND_MAX)*(xMax - xMin);
                float randZ = zMin + ((float)rand()/RAND_MAX)*(zMax - zMin);
                glPushMatrix();
                glTranslatef(randX, 0.0f, randZ);
                drawPerson(g.timeSec*1.0f + e);
                glPopMatrix();
            }
        }
    };

    drawParkStrip(LxMin, LxMax, -1.0f);
    drawParkStrip(RxMin, RxMax,  1.0f);
}
static inline void beginGlow()  { glDisable(GL_LIGHTING); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE); }
static inline void endGlow()    { glDisable(GL_BLEND); glEnable(GL_LIGHTING); }

static void glowBillboard(float x,float y,float z,float s,float a)
{
    beginGlow();
    glColor4f(1.0f, 0.95f, 0.7f, a);
    glPushMatrix();
    glTranslatef(x,y,z);
    // face camera in XZ only (simple)
    glBegin(GL_QUADS);
    glVertex3f(-s,  s, 0); glVertex3f( s,  s, 0);
    glVertex3f( s, -s, 0); glVertex3f(-s, -s, 0);
    glEnd();
    glPopMatrix();
    endGlow();
}
static void drawParkLampPost(float x,float z)
{
    GLUquadric* q = gluNewQuadric();
    glPushMatrix(); glTranslatef(x,0,z);

    // pole
    glColor3f(0.28f,0.28f,0.30f);
    glPushMatrix(); glRotatef(-90,1,0,0); gluCylinder(q,0.06,0.06,2.6,10,1); glPopMatrix();

    // head
    glColor3f(0.20f,0.20f,0.22f);
    glPushMatrix(); glTranslatef(0,2.6f,0); glutSolidCube(0.25f); glPopMatrix();

    // bulb + glow (night only)
    if (g.currentMode>=4){
        // inner bulb
        glowBillboard(x,2.65f,z,0.15f,0.15f);
        // down cone (fake)
        beginGlow();
        glColor4f(1.0f,0.95f,0.75f,0.06f);
        glBegin(GL_TRIANGLES);
        glVertex3f(0,2.6f,0);
        glVertex3f( 0.7f,0.0f, 0.7f);
        glVertex3f(-0.7f,0.0f, 0.7f);

        glVertex3f(0,2.6f,0);
        glVertex3f(-0.7f,0.0f,-0.7f);
        glVertex3f( 0.7f,0.0f,-0.7f);
        glEnd();
        endGlow();
    }

    glPopMatrix();
    gluDeleteQuadric(q);
}
static void drawFairyString(float x1,float y,float z1, float x2,float z2,
                            int bulbs=18, float sag=0.8f, float size=0.07f)
{
    for (int i=0;i<=bulbs;i++){
        float t = i/(float)bulbs;
        float x = x1 + t*(x2 - x1);
        float z = z1 + t*(z2 - z1);
        float yy= y - 4.0f*sag*(t*(1.0f-t)); // simple sag curve

        // twinkle
        float w = 0.6f + 0.4f*std::sin(g.timeSec*2.0f + i*0.7f);
        glowBillboard(x, yy, z, size*(0.8f + 0.6f*w), 0.10f + 0.12f*w);
    }
}
static void drawTreeWrapLights(float x,float z,float baseY=1.2f,float h=1.0f,int rings=3,int bulbsPer=12)
{
    for (int r=0; r<rings; ++r){
        float y = baseY + r*(h/(float)std::max(1,rings-1));
        for (int i=0;i<bulbsPer;i++){
            float a = (i/(float)bulbsPer)*6.2831853f + r*0.4f;
            float radius = 0.45f + 0.05f*r;
            float bx = x + std::cos(a)*radius;
            float bz = z + std::sin(a)*radius;
            float tw = 0.5f + 0.5f*std::sin(g.timeSec*2.5f + 0.9f*i + 0.6f*r);
            glowBillboard(bx,y,bz,0.05f*(0.8f+0.6f*tw), 0.09f+0.10f*tw);
        }
    }
}
void drawNightCityLights()
{
    if (g.currentMode < 4) return; // Evening + Night

    // Park lamp rows along both park paths (match your park bands)
    const float zMin=-90.0f, zMax=90.0f;
    const float LxPath=-13.5f, RxPath=13.5f; // center lines of the park paths
    for (float z=zMin; z<=zMax; z+=8.0f){
        drawParkLampPost(LxPath, z);
        drawParkLampPost(RxPath, z);
    }

    // Fairy strings across each stall row (both sides)
    for (int k=0;k<6;k++){
        float z = -75.0f + k*25.0f;
        // Left stalls sit near x≈-9…-10 → string across park width
        drawFairyString(-17.0f, 2.3f, z, -9.0f,  z, 16, 0.7f, 0.07f);
        // Right side
        drawFairyString(  9.0f, 2.3f, z, 17.0f, z, 16, 0.7f, 0.07f);
    }

    // Wrap some trees with lights (sparse so it feels tasteful)
    for (int i=0;i<10;i++){
        float t = i/9.0f;
        float z = -80.0f + t*(160.0f);
        drawTreeWrapLights(-14.5f + std::sin(i*0.8f)*1.0f, z, 1.1f, 1.0f, 3, 10);
        drawTreeWrapLights( 14.5f + std::cos(i*0.7f)*1.0f, z, 1.1f, 1.0f, 3, 10);
    }

    // Extra strings near overpass or plazas (optional; tweak coords)
    // drawFairyString(-6.0f, 3.0f, -10.0f, 6.0f, -10.0f, 20, 0.9f, 0.08f);
}
// Zebra across the road (stripes run across X, length along Z)

static void bulb(float x,float y,float z,float s,float a)
{
    beginGlow();
    glColor4f(1.0f,0.95f,0.75f,a);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(x,y,z);
    for (int i=0;i<=18;i++){
        float th=i*(2.f*PI/18.f);
        glVertex3f(x+std::cos(th)*s, y, z+std::sin(th)*s);
    }
    glEnd();
    endGlow();
}

// Ferris wheel (simple spokes + cabins)
static void drawFerrisWheel(float x,float z,float R=5.5f)
{
    float yBase=0.2f, hubY=4.5f;
    float ang = g.timeSec * 0.25f;  // rotation speed

    // supports
    glColor3f(0.55f,0.56f,0.60f);
    glPushMatrix(); glTranslatef(x,0,z);
    glPushMatrix(); glTranslatef(0,0,0);
    glBegin(GL_QUADS); // base slab
    glVertex3f(-2.0f,0.0f,-1.2f); glVertex3f(2.0f,0.0f,-1.2f);
    glVertex3f(2.0f,0.0f, 1.2f); glVertex3f(-2.0f,0.0f, 1.2f);
    glEnd();
    // A-frames
    for (int s=-1; s<=1; s+=2){
        glPushMatrix(); glTranslatef(0,0,s*0.8f);
        glBegin(GL_LINES);
        glVertex3f(-1.6f,0,0); glVertex3f(0.0f,hubY,0);
        glVertex3f( 1.6f,0,0); glVertex3f(0.0f,hubY,0);
        glEnd();
        glPopMatrix();
    }

    // wheel rim + spokes
    glColor3f(0.82f,0.83f,0.86f);
    glPushMatrix(); glTranslatef(0,hubY,0); glRotatef(ang*180.f/PI,0,0,1);

    // rim
    glBegin(GL_LINE_LOOP);
    for (int i=0;i<36;i++){
        float th=i*(2.f*PI/36.f);
        glVertex3f(std::cos(th)*R, std::sin(th)*R, 0);
    }
    glEnd();

    // spokes + cabins
    int cabins = 12;
    for (int i=0;i<cabins;i++){
        float th = i*(2.f*PI/cabins);
        float cx = std::cos(th)*R, cy=std::sin(th)*R;
        glBegin(GL_LINES); glVertex3f(0,0,0); glVertex3f(cx,cy,0); glEnd();

        // cabin (little box hanging)
        float hang = th + PI/2.0f; // keep cabin upright
        float cs = std::cos(-ang + hang), sn = std::sin(-ang + hang);
        float ux = cs*0.0f - sn*1.0f;
        float uy = sn*0.0f + cs*1.0f;

        glPushMatrix();
        glTranslatef(cx, cy, 0);
        glTranslatef(0, -0.8f, 0);
        glColor3f(0.9f,0.1f,0.2f);
        glScalef(0.7f,0.6f,0.7f);
        glutSolidCube(0.6f);
        glPopMatrix();

        if (g.currentMode>=4) bulb(cx, cy-0.2f, 0.0f, 0.08f, 0.12f);
    }

    glPopMatrix(); // wheel
    glPopMatrix(); // root
}

// Carousel (merry-go-round)
static void drawCarousel(float x,float z,float R=3.0f)
{
    float y=0.0f;
    float ang = g.timeSec * 0.6f;

    glPushMatrix(); glTranslatef(x,y,z);
    // base
    glColor3f(0.75f,0.15f,0.18f);
    glPushMatrix(); glTranslatef(0,0.25f,0); glScalef(R*1.2f,0.5f,R*1.2f); glutSolidCube(1.0f); glPopMatrix();

    // roof
    glColor3f(0.95f,0.25f,0.25f);
    glPushMatrix(); glTranslatef(0,3.0f,0); glRotatef(-90,1,0,0);
    glutSolidCone(R*1.15f, 1.2f, 24, 1);
    glPopMatrix();

    // center pole
    glColor3f(0.85f,0.80f,0.70f);
    GLUquadric* q = gluNewQuadric();
    glPushMatrix(); glTranslatef(0,0.25f,0); glRotatef(-90,1,0,0);
    gluCylinder(q,0.12f,0.12f,2.8f,14,1);
    glPopMatrix();

    // horses (boxes) moving up/down
    int n = 8;
    for (int i=0;i<n;i++){
        float th = i*(2.f*PI/n) + ang;
        float hx = std::cos(th)* (R*0.8f);
        float hz = std::sin(th)* (R*0.8f);
        float bob = 0.35f*std::sin(g.timeSec*1.6f + i*0.9f);

        // pole
        glPushMatrix(); glTranslatef(hx,0.3f, hz); glRotatef(-90,1,0,0);
        gluCylinder(q,0.05f,0.05f,2.2f,12,1); glPopMatrix();

        // horse
        glColor3f(0.95f,0.85f,0.45f);
        glPushMatrix();
        glTranslatef(hx, 1.2f + bob, hz);
        glScalef(0.6f,0.4f,1.0f);
        glutSolidCube(0.6f);
        glPopMatrix();

        if (g.currentMode>=4) bulb(hx, 2.9f, hz, 0.05f, 0.08f);
    }
    gluDeleteQuadric(q);
    glPopMatrix();
}

// Big pendulum “ram swing” (pirate ship)
static void drawRamSwing(float x,float z)
{
    float A = 30.0f * PI/180.0f;           // amplitude
    float w = 0.8f;                         // speed
    float theta = A * std::sin(g.timeSec * w);

    // A-frame supports
    glColor3f(0.45f,0.46f,0.48f);
    glPushMatrix(); glTranslatef(x,0,z);
    glBegin(GL_LINES);
    glVertex3f(-2.5f,0,-1.0f); glVertex3f(0,5.2f,0);
    glVertex3f( 2.5f,0,-1.0f); glVertex3f(0,5.2f,0);
    glVertex3f(-2.5f,0, 1.0f); glVertex3f(0,5.2f,0);
    glVertex3f( 2.5f,0, 1.0f); glVertex3f(0,5.2f,0);
    glEnd();

    // ship body (simple)
    glPushMatrix();
    glTranslatef(0,5.2f,0);
    glRotatef(theta*180.f/PI, 0,0,1); // swing in X-Y plane
    glTranslatef(0,-2.2f,0);

    glColor3f(0.70f,0.35f,0.18f);
    glPushMatrix(); glScalef(4.6f,0.6f,1.6f); glutSolidCube(1.0f); glPopMatrix();
    glPushMatrix(); glTranslatef(0,0.6f,0); glScalef(3.6f,0.4f,1.4f); glutSolidCube(1.0f); glPopMatrix();

    // seat rows
    glColor3f(0.85f,0.55f,0.25f);
    for (int i=-2;i<=2;i++){
        glPushMatrix(); glTranslatef(i*0.8f,0.45f,0); glScalef(0.6f,0.2f,1.2f); glutSolidCube(1.0f); glPopMatrix();
    }

    glPopMatrix(); // ship
    glPopMatrix(); // root
}

// ----------------------- AMUSEMENT ZONES ON BOTH SIDES -----------------------
void drawAmusementZones()
{
    // Place zones in the empty bands behind your front-row buildings,
    // roughly where you put extra buildings.
    const float Lx = -23.0f, Rx = 23.0f;

    // Left zone pad
    glDisable(GL_LIGHTING);
    glColor3f(0.10f,0.35f,0.12f);
    glBegin(GL_QUADS);
    glVertex3f(Lx-4.0f, 0.001f, -85.0f); glVertex3f(Lx+6.0f, 0.001f, -85.0f);
    glVertex3f(Lx+6.0f, 0.001f,  20.0f); glVertex3f(Lx-4.0f, 0.001f,  20.0f);
    glEnd();
    // Right zone pad
    glColor3f(0.10f,0.35f,0.12f);
    glBegin(GL_QUADS);
    glVertex3f(Rx-6.0f, 0.001f, -20.0f); glVertex3f(Rx+4.0f, 0.001f, -20.0f);
    glVertex3f(Rx+4.0f, 0.001f,  85.0f); glVertex3f(Rx-6.0f, 0.001f,  85.0f);
    glEnd();
    glEnable(GL_LIGHTING);

    // Left: Ferris + Carousel + small kiosk line
    drawFerrisWheel(Lx+0.5f, -60.0f, 5.8f);
    drawCarousel  (Lx+0.5f, -20.0f, 7.0f);
    drawRamSwing  (Lx+0.5f,  10.0f);

    // Right: mirrored placement
    /*drawFerrisWheel(Rx-0.5f,  60.0f, 5.8f);
    drawCarousel  (Rx-0.5f,  20.0f, 3.0f);
    drawRamSwing  (Rx-0.5f, -10.0f);*/

    // Mode-based crowds around rides (more in evening, fewer at night)
    int crowd = 0;
    if      (g.currentMode == 3) crowd = 18;  // afternoon – busy
    else if (g.currentMode == 4) crowd = 12;  // evening – medium
    else if (g.currentMode == 5) crowd = 4;   // night – sparse
    else                         crowd = 6;   // morning/noon – light

    auto crowdScatter = [&](float cx,float cz,float rx,float rz){
        for (int i=0;i<crowd;i++){
            float a = (i/(float)crowd)*2*PI + 0.7f*i;
            float r = (0.4f + 0.6f*std::fmod(i*0.37f,1.0f));
            float x = cx + std::cos(a)*rx*r;
            float z = cz + std::sin(a)*rz*r;
            glPushMatrix(); glTranslatef(x,0.0f,z); drawPerson(g.timeSec*0.35f + i*0.2f); glPopMatrix();
        }
    };
    crowdScatter(Lx+0.5f, -20.0f, 4.0f, 3.0f);
    crowdScatter(Rx-0.5f,  20.0f, 4.0f, 3.0f);
}



// -------------------------- Compose scene --------------------------
void drawScene()
{
    drawSky();drawCloudsSky();
    drawSkyBirds();
    drawHills();
    drawTrees();
    drawGarden();
    drawBuildings();

    drawRoad();

    // ⬇️ Add here so they appear above the ground
    drawLaneLines();
    drawZebraCrossing(-5.0f);   // example crossing before origin
    drawZebraCrossing(15.0f);   // another one further down


    drawFlyoverTraffic();
    drawOverpassPedestrians();
    drawAmusementZones();
    drawTrafficLights();
    drawStreetLamps();
    drawCars();
    drawPedestrians();
    drawWetRoadSheen();

    drawSchool();
    drawFoodStalls();
    drawTrafficLights();
    drawMallsAndRestaurants();
    drawSun();
    drawMoonAndStars();
}


// -------------------------- GLUT Callbacks --------------------------
void display()
{
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // Camera
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    int w = glutGet(GLUT_WINDOW_WIDTH);
    int h = glutGet(GLUT_WINDOW_HEIGHT);
    float aspect = (h > 0) ? (float)w / (float)h : 1.0f;
    gluPerspective(60.0, aspect, 0.1, 600.0);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    // Compute camera position from spherical coords
    float yawRad = deg2rad(g.camYaw);
    float pitchRad = deg2rad(g.camPitch);
    float cx = g.camTarget[0] + g.camDist * std::cos(pitchRad) * std::cos(yawRad);
    float cy = g.camTarget[1] + g.camDist * std::sin(pitchRad);
    float cz = g.camTarget[2] + g.camDist * std::cos(pitchRad) * std::sin(yawRad);
    gluLookAt(cx, cy, cz, g.camTarget[0], g.camTarget[1], g.camTarget[2], 0.0, 1.0, 0.0);

    applyLightingForMode();
    drawScene();

    glutSwapBuffers();
}

void reshape(int w, int h)
{
    glViewport(0, 0, w, h);
}

void timerCB(int /*value*/)
{
    const float dt = 1.0f / 60.0f;
    updateScene(dt);
    glutPostRedisplay();
    glutTimerFunc(16, timerCB, 0);
}

void specialKeyCB(int key, int /*x*/, int /*y*/)
{
    const float yawStep = 3.0f;
    const float pitchStep = 2.0f;

    if (key == GLUT_KEY_LEFT)
        g.camYaw -= yawStep;
    if (key == GLUT_KEY_RIGHT)
        g.camYaw += yawStep;
    if (key == GLUT_KEY_UP)
        g.camPitch += pitchStep;
    if (key == GLUT_KEY_DOWN)
        g.camPitch -= pitchStep;

    if (g.camYaw > 360.0f)
        g.camYaw -= 360.0f;
    if (g.camYaw < 0.0f)
        g.camYaw += 360.0f;

    g.camPitch = clampf(g.camPitch, -85.0f, 85.0f);
    glutPostRedisplay();
}

void keyCB(unsigned char key, int /*x*/, int /*y*/)
{
    switch (key)
    {
    case '[':
    case '{':
        g.camDist = std::max(6.0f, g.camDist - 2.0f);
        break;
    case ']':
    case '}':
        g.camDist = std::min(200.0f, g.camDist + 2.0f);
        break;
    case 'm':
    case 'M':
        g.currentMode += 1;
        if (g.currentMode > 5)
            g.currentMode = 1;
        if (g.currentMode == 2)
            triggerSchoolBell();
        break;
    case 'p':
    case 'P':
        g.paused = !g.paused;
        break;
    case 'l':
    case 'L':
        g.extraLightsOn = !g.extraLightsOn;
        break;
    case 'o':
    case 'O':
        g.orbitCam = !g.orbitCam;
        break;
    case '+':
    case '=':
        g.orbitSpeed = std::min(60.0f, g.orbitSpeed + 2.0f);
        break;
    case '-':
    case '_':
        g.orbitSpeed = std::max(2.0f, g.orbitSpeed - 2.0f);
        break;
    case 'r':
    case 'R':
        resetScene();
        break;

    case '1':
        g.currentMode = 1;
        break;
    case '2':
        g.currentMode = 2;
        triggerSchoolBell();
        break;
    case '3':
        g.currentMode = 3;
        break;
    case '4':
        g.currentMode = 4;
        break;
    case '5':
        g.currentMode = 5;
        break;
    case 27: /* ESC */
        std::exit(0);
    }
    glutPostRedisplay();
}

// -------------------------- Night helpers --------------------------
void enableBuildingWindowEmissive(bool on) { g.lightsOn = on; }

int main(int argc, char **argv)
{
    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB | GLUT_DEPTH);
    glutInitWindowSize(1280, 720);
    glutCreateWindow("Daily City Life 3D - Morning → Night (Sun & Moon)");

    initGL();
    resetScene();

    glutDisplayFunc(display);
    glutReshapeFunc(reshape);
    glutKeyboardFunc(keyCB);
    glutSpecialFunc(specialKeyCB);
    glutTimerFunc(16, timerCB, 0);

    glutMainLoop();
    return 0;
}
