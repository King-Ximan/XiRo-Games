// XiWorld 1.43 - checks the four-legged rig (XiWorld/Quadruped.cpp) on its own, with no Windows:
//   g++ -std=c++17 -O1 -DXI_QUAD_STANDALONE -I Xi4D tools/quadruped-test/quadruped_test.cpp XiWorld/Quadruped.cpp -o qt && ./qt [dump.txt]
// Each animal walks, trots, gallops, turns on the spot, stops and stands. Fails if a planted paw slides, a joint bends
// the wrong way, a number goes bad, a paw ends up out of reach, or the gait never changes with speed.
#include "Quadruped.h"
#include <cstdio>
#include <cmath>
using namespace XiWorld::Quad;

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("FAIL: " __VA_ARGS__); std::printf("\n"); } } while (0)

static bool Finite(V3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

int main(int argc, char** argv)
{
    FILE* dump = argc > 1 ? std::fopen(argv[1], "w") : nullptr;
    const char* names[] = { "jaguar", "perro", "lion", "lioness", "tiger", "deer", "bear" };
    for (int s = 0; s < static_cast<int>(Species::Count); ++s)
    {
        Rig rig;
        rig.Setup(static_cast<Species>(s));
        V3 pos(0, 0, 0);
        float yaw = 0.0f, t = 0.0f, dt = 1.0f / 60.0f;
        rig.Reset(pos, yaw);
        float maxSlide = 0.0f, maxGallop = 0.0f, maxTrot = 0.0f;
        int wrongKnee = 0, bad = 0, steps = 0;
        V3 lastFoot[4]; bool lastPlanted[4];
        for (int i = 0; i < 4; ++i) { lastFoot[i] = rig.Foot(i); lastPlanted[i] = true; }
        // Script: stand 1 s, walk 4 s, trot 4 s, gallop 4 s, slow to a stop 2 s, turn on the spot 3 s, stand 3 s.
        for (int frame = 0; frame < 60 * 21; ++frame)
        {
            float sec = frame * dt;
            float legH = 0.5f * (rig.P().shoulderH + rig.P().hipH);
            float vf = std::sqrt(9.81f * legH);
            float speed = sec < 1 ? 0 : sec < 5 ? 0.25f * vf : sec < 9 ? 0.75f * vf : sec < 13 ? 1.8f * vf : sec < 15 ? 1.8f * vf * (15 - sec) / 2 : 0;
            float turn = (sec >= 15 && sec < 18) ? 1.2f : 0.0f;
            yaw += turn * dt;
            pos = pos + V3(std::sin(yaw), 0, -std::cos(yaw)) * (speed * dt);
            t += dt;
            rig.Update(dt, pos, yaw, t);
            maxTrot = std::fmax(maxTrot, rig.Weight(1));
            maxGallop = std::fmax(maxGallop, rig.Weight(2));
            for (int i = 0; i < 4; ++i)
            {
                V3 f = rig.Foot(i);
                if (!Finite(f) || !Finite(rig.Knee(i)) || !Finite(rig.Ankle(i))) ++bad;
                if (rig.Planted(i) && lastPlanted[i]) maxSlide = std::fmax(maxSlide, Len(f - lastFoot[i]));
                if (!rig.Planted(i) && lastPlanted[i]) ++steps;
                lastPlanted[i] = rig.Planted(i);
                lastFoot[i] = f;
                // Knees forward, elbows back, measured against the line from the hip/shoulder to the ankle.
                V3 root = rig.Root(i), knee = rig.Knee(i), ankle = rig.Ankle(i);
                V3 dir = Norm(ankle - root);
                V3 off = (knee - root) - dir * Dot(knee - root, dir);
                float fwd = Dot(off, rig.Forward());
                bool front = i < 2;
                if (Len(off) > 0.01f && ((front && fwd > 0.005f) || (!front && fwd < -0.005f))) ++wrongKnee;
                // A paw never ends up out of reach of its leg.
                float reach = front ? rig.P().upperArm + rig.P().foreArm + rig.P().pawF : rig.P().thigh + rig.P().shin + rig.P().meta;
                CHECK(Len(f - root) < reach * 1.6f, "%s leg %d out of reach at %.2f s (%.2f m)", names[s], i, sec, Len(f - root));
            }
            for (auto const& sh : rig.Shapes())
                if (!Finite(sh.a) || !Finite(sh.b) || !Finite(sh.centre) || !Finite(sh.ax)) { ++bad; break; }
            if (dump && (frame % 6 == 0))
            {
                std::fprintf(dump, "F %s %.3f %.3f %.3f %.3f\n", names[s], sec, rig.Weight(0), rig.Weight(1), rig.Weight(2));
                for (auto const& sh : rig.Shapes())
                {
                    if (sh.kind == Shape::Limb) std::fprintf(dump, "L %d %.4f %.4f %.4f %.4f %.4f %.4f %.4f\n", sh.colour, sh.a.x, sh.a.y, sh.a.z, sh.b.x, sh.b.y, sh.b.z, sh.radius);
                    else std::fprintf(dump, "B %d %d %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f\n", sh.colour, (int)sh.kind,
                                      sh.centre.x, sh.centre.y, sh.centre.z, sh.ax.x, sh.ax.y, sh.ax.z, sh.ay.x, sh.ay.y, sh.ay.z, sh.az.x, sh.az.y, sh.az.z);
                }
            }
        }
        bool robot = rig.P().robot;
        CHECK(bad == 0, "%s: %d bad numbers", names[s], bad);
        CHECK(maxSlide < 0.002f, "%s: a planted paw slid %.4f m", names[s], maxSlide);
        CHECK(wrongKnee == 0, "%s: %d frames with a knee or elbow bent the wrong way", names[s], wrongKnee);
        CHECK(maxTrot > 0.5f, "%s: never trotted (%.2f)", names[s], maxTrot);
        CHECK(robot || maxGallop > 0.5f, "%s: never galloped (%.2f)", names[s], maxGallop);
        CHECK(steps > 30, "%s: only %d steps", names[s], steps);
        // Standing still at the end: every paw down.
        for (int i = 0; i < 4; ++i) CHECK(rig.Planted(i), "%s: paw %d still in the air when standing", names[s], i);
        std::printf("%-8s steps %3d  slide %.4f m  trot %.2f  gallop %.2f  shapes %zu\n", names[s], steps, maxSlide, maxTrot, maxGallop, rig.Shapes().size());
    }
    if (dump) std::fclose(dump);
    std::printf(g_fail ? "Quadruped test: FAIL (%d)\n" : "Quadruped test: PASS\n", g_fail);
    return g_fail ? 1 : 0;
}
