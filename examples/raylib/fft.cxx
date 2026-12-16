To drive the self-healing force-directed graph with live audio in Raylib, we tap into Raylib's PCM audio stream processor callbacks, run a Real Fast Fourier Transform (RFFT) on incoming PCM samples, log-bin the output into **Bass**, **Mid**, and **Treble** bands, and modulate the spring rest lengths ($d_{rest}$) and node radii dynamically.

---

### Audio-Driven Graph Architecture

1. **Audio Tap:** Intercept PCM buffers via `AttachAudioStreamProcessor`.
2. **Spectral Analysis:** Apply a **Hann Window** to smooth sample boundaries, execute FFT, and bucket frequency magnitudes into 3 normalized ranges (Bass: 20–250Hz, Mid: 250–4000Hz, Treble: 4kHz–20kHz).
3. **Graph Modulation:**
* **Bass** drives **Node Scale/Pulse**.
* **Mid/Treble** drives **Edge Rest-Lengths**, causing the graph structure to physically expand, twist, and breathe to the rhythm.



```cpp
#include "raylib.h"
#include "raymath.h"
#include <vector>
#include <cmath>
#include <complex>

#define FFT_SIZE 512
#define PI 3.14159265358979323846f

// --- 1. FFT Processing & Frequency Band State ---
struct AudioSpectrum {
    float rawSamples[FFT_SIZE];
    float bassEnergy = 0.0f;   // 20Hz  - 250Hz  (Drives Node Radius)
    float midEnergy = 0.0f;    // 250Hz - 4000Hz (Drives Primary Spring Rest Length)
    float trebleEnergy = 0.0f; // 4kHz  - 20kHz  (Drives Secondary Branch Expansion)
} g_Audio;

// Simple Cooley-Tukey Radix-2 FFT Algorithm
void FastFourierTransform(std::complex<float>* x, int N) {
    if (N <= 1) return;
    std::complex<float> even[N / 2], odd[N / 2];
    for (int i = 0; i < N / 2; ++i) {
        even[i] = x[i * 2];
        odd[i] = x[i * 2 + 1];
    }
    FastFourierTransform(even, N / 2);
    FastFourierTransform(odd, N / 2);
    for (int k = 0; k < N / 2; ++k) {
        std::complex<float> t = std::polar(1.0f, -2.0f * PI * k / N) * odd[k];
        x[k] = even[k] + t;
        x[k + N / 2] = even[k] - t;
    }
}

// Raylib Audio Callback Handler
void AudioProcessCallback(void* buffer, unsigned int frames) {
    float* samples = (float*)buffer;
    int sampleCount = (frames < FFT_SIZE) ? frames : FFT_SIZE;

    std::complex<float> fftBuffer[FFT_SIZE];
    for (int i = 0; i < FFT_SIZE; ++i) {
        if (i < sampleCount) {
            // Apply Hann Windowing to eliminate spectral leakage
            float window = 0.5f * (1.0f - cosf(2.0f * PI * i / (FFT_SIZE - 1)));
            fftBuffer[i] = std::complex<float>(samples[i * 2] * window, 0.0f); // Left channel
        } else {
            fftBuffer[i] = std::complex<float>(0.0f, 0.0f);
        }
    }

    FastFourierTransform(fftBuffer, FFT_SIZE);

    // Compute Magnitude Buckets (Sample Rate assumed 44.1kHz -> ~43Hz resolution per bin)
    float b = 0.0f, m = 0.0f, t = 0.0f;
    for (int i = 1; i < FFT_SIZE / 2; ++i) {
        float mag = std::abs(fftBuffer[i]);
        if (i <= 6)       b += mag; // ~40Hz  - 258Hz
        else if (i <= 93) m += mag; // ~258Hz - 4000Hz
        else              t += mag; // ~4kHz  - 20kHz
    }

    // Smooth & normalize inputs into the global spectrum struct
    g_Audio.bassEnergy   = Lerp(g_Audio.bassEnergy,   b * 0.05f, 0.2f);
    g_Audio.midEnergy    = Lerp(g_Audio.midEnergy,    m * 0.02f, 0.2f);
    g_Audio.trebleEnergy = Lerp(g_Audio.trebleEnergy, t * 0.01f, 0.2f);
}

```

---

### 2. Audio-Driven Force-Directed Graph Solver

We extend the **Hooke's Spring Law** and **Node Radius Equations** by applying the spectrum updates directly inside the physics frame.

```cpp
struct Node {
    Vector3 pos;
    Vector3 vel;
    float baseRadius;
    float currentRadius;
};

struct Edge {
    int u, v;
    float baseRestLength;
    float currentRestLength;
    int frequencyGroup; // 0 = Mid-Driven, 1 = Treble-Driven
};

void UpdateAudioDrivenPhysics(Node* nodes, int nodeCount, Edge* edges, int edgeCount, float dt) {
    const float k_repel   = 3.0f;
    const float k_spring  = 2.0f;
    const float k_gravity = 0.5f; // Center self-healing factor
    const float damping   = 0.82f;

    // 1. Modulate Node Scale & Spring Rest-Lengths from FFT Energy
    for (int i = 0; i < nodeCount; i++) {
        nodes[i].currentRadius = nodes[i].baseRadius * (1.0f + g_Audio.bassEnergy * 1.5f);
    }

    for (int i = 0; i < edgeCount; i++) {
        float energy = (edges[i].frequencyGroup == 0) ? g_Audio.midEnergy : g_Audio.trebleEnergy;
        // Dynamic expanding/contracting spring length
        edges[i].currentRestLength = edges[i].baseRestLength * (1.0f + energy * 0.8f);
    }

    // 2. Node Repulsion
    for (int i = 0; i < nodeCount; i++) {
        for (int j = i + 1; j < nodeCount; j++) {
            Vector3 dir = Vector3Subtract(nodes[i].pos, nodes[j].pos);
            float dist = Vector3Length(dir) + 0.001f;
            Vector3 force = Vector3Scale(Vector3Normalize(dir), k_repel / (dist * dist));
            
            nodes[i].vel = Vector3Add(nodes[i].vel, Vector3Scale(force, dt));
            nodes[j].vel = Vector3Subtract(nodes[j].vel, Vector3Scale(force, dt));
        }
    }

    // 3. Modulated Spring Attraction
    for (int i = 0; i < edgeCount; i++) {
        Edge& e = edges[i];
        Vector3 dir = Vector3Subtract(nodes[e.v].pos, nodes[e.u].pos);
        float dist = Vector3Length(dir);
        float delta = dist - e.currentRestLength;
        Vector3 force = Vector3Scale(Vector3Normalize(dir), k_spring * delta);

        nodes[e.u].vel = Vector3Add(nodes[e.u].vel, Vector3Scale(force, dt));
        nodes[e.v].vel = Vector3Subtract(nodes[e.v].vel, Vector3Scale(force, dt));
    }

    // 4. Integrator & Self-Healing Origin Gravity Pull
    for (int i = 0; i < nodeCount; i++) {
        Vector3 centerPull = Vector3Scale(nodes[i].pos, -k_gravity);
        nodes[i].vel = Vector3Add(nodes[i].vel, Vector3Scale(centerPull, dt));
        nodes[i].vel = Vector3Scale(nodes[i].vel, damping);
        nodes[i].pos = Vector3Add(nodes[i].pos, Vector3Scale(nodes[i].vel, dt));
    }
}

```

---

### 3. Application Loop with Audio Processor Attachment

```cpp
int main() {
    InitWindow(1280, 720, "FFT Audio Reactive Graph Physics");
    InitAudioDevice();

    Music track = LoadMusicStream("ambient_groove.mp3");
    PlayMusicStream(track);
    
    // Attach Audio Processor Callback to stream PCM buffer
    AttachAudioStreamProcessor(track.stream, AudioProcessCallback);

    // Construct Graph Nodes
    std::vector<Node> nodes = {
        { { 0.0f,  1.0f, 0.0f }, {0}, 0.2f, 0.2f },
        { { -1.5f, -1.0f, 0.5f }, {0}, 0.2f, 0.2f },
        { { 1.5f, -1.0f, -0.5f }, {0}, 0.2f, 0.2f },
        { { 0.0f,  0.0f,  1.5f }, {0}, 0.25f, 0.25f }
    };

    std::vector<Edge> edges = {
        { 0, 1, 2.0f, 2.0f, 0 },
        { 0, 2, 2.0f, 2.0f, 0 },
        { 1, 2, 2.0f, 2.0f, 1 },
        { 3, 0, 1.5f, 1.5f, 1 }
    };

    Camera3D camera = { 0 };
    camera.position = (Vector3){ 0.0f, 3.0f, 7.0f };
    camera.target = (Vector3){ 0.0f, 0.0f, 0.0f };
    camera.up = (Vector3){ 0.0f, 1.0f, 0.0f };
    camera.fovy = 45.0f;
    camera.projection = CAMERA_PERSPECTIVE;

    SetTargetFPS(60);

    while (!WindowShouldClose()) {
        UpdateMusicStream(track);
        float dt = GetFrameTime();

        // 1. Solve Force-Directed Graph driven by FFT Energy
        UpdateAudioDrivenPhysics(nodes.data(), nodes.size(), edges.data(), edges.size(), dt);

        // 2. Render Scene
        BeginDrawing();
            ClearBackground(BLACK);
            BeginMode3D(camera);

                // Render Edges (Thin connections dynamically stretching)
                for (const auto& edge : edges) {
                    DrawLine3D(nodes[edge.u].pos, nodes[edge.v].pos, 
                              (edge.frequencyGroup == 0) ? CYAN : PURPLE);
                }

                // Render Nodes (Pulsing balls driven by Bass)
                for (const auto& node : nodes) {
                    DrawSphere(node.pos, node.currentRadius, RED);
                    DrawSphereWires(node.pos, node.currentRadius + 0.02f, 8, 8, GOLD);
                }

            EndMode3D();

            // Debug Spectrum Meters
            DrawRectangle(20, 20, (int)(g_Audio.bassEnergy * 100), 15, RED);
            DrawText("BASS (Scale)", 130, 20, 16, WHITE);
            
            DrawRectangle(20, 45, (int)(g_Audio.midEnergy * 100), 15, CYAN);
            DrawText("MID (Spring 1)", 130, 45, 16, WHITE);
            
            DrawRectangle(20, 70, (int)(g_Audio.trebleEnergy * 100), 15, PURPLE);
            DrawText("TREBLE (Spring 2)", 130, 70, 16, WHITE);

        EndDrawing();
    }

    DetachAudioStreamProcessor(track.stream, AudioProcessCallback);
    UnloadMusicStream(track);
    CloseAudioDevice();
    CloseWindow();
    return 0;
}

```