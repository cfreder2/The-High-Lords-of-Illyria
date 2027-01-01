// A stroke of the spade, moment by moment (skinned.cpp: Stroke, delve). Made to be shaped by hand in Blender:
// tools/dig/dig.py lays it out there and writes this file from what was changed.
//   when, {the spade's edge}, {the way up its shaft}, his forward hand up the shaft, tilt, lean, turn, sink, on, over, earth
constexpr Stroke kStrokes[] = {
    {0.00f, {{0.74f, 0.06f, 0.16f}}, {{-0.44f, -0.12f, 0.89f}}, 0.86f, 0, 20, 4, 0.05f, 0.00f, 0.00f, 0},    // poised
    {0.10f, {{0.76f, 0.04f, 0.24f}}, {{-0.40f, -0.12f, 0.91f}}, 0.90f, 0, 14, 2, 0.02f, -0.03f, 0.00f, 0},   // drawn up
    {0.22f, {{0.80f, 0.02f, -0.24f}}, {{-0.38f, -0.10f, 0.92f}}, 0.98f, 0, 36, 4, 0.13f, 0.10f, 0.02f, 0},   // driven in
    {0.30f, {{0.82f, 0.02f, -0.27f}}, {{-0.44f, -0.10f, 0.89f}}, 0.96f, 0, 40, 4, 0.17f, 0.10f, 0.02f, 0},   // and leant on
    {0.42f, {{0.90f, 0.02f, -0.08f}}, {{-0.76f, -0.14f, 0.64f}}, 0.86f, 0, 46, -6, 0.25f, -0.04f, -0.03f, 0.8f},  // the shaft borne down
    {0.54f, {{0.94f, 0.10f, 0.34f}}, {{-0.87f, -0.20f, 0.45f}}, 0.72f, 0, 30, -8, 0.12f, -0.05f, -0.04f, 1},  // lifted, with his legs
    {0.64f, {{0.74f, 0.86f, 0.62f}}, {{-0.66f, -0.72f, 0.24f}}, 0.64f, 8, 16, 34, 0.05f, 0.00f, 0.06f, 1},    // swung
    {0.70f, {{0.46f, 1.12f, 0.84f}}, {{-0.34f, -0.93f, 0.10f}}, 0.66f, 40, 10, 58, 0.03f, 0.02f, 0.10f, 0.9f},  // thrown
    {0.77f, {{0.30f, 1.16f, 0.92f}}, {{-0.18f, -0.98f, 0.03f}}, 0.68f, 82, 9, 66, 0.03f, 0.02f, 0.11f, 0},
    {0.89f, {{0.62f, 0.66f, 0.40f}}, {{-0.45f, -0.55f, 0.70f}}, 0.78f, 24, 16, 28, 0.05f, 0.00f, 0.05f, 0},  // and back
};
