void kernel(ivec3 cell, inout uvec2 veil) {
    uvec2 history = hc_read_history(cell);
    uint jitter = history.y;
    if (jitter == 0u) {
        jitter = 1u + ((uint(cell.x) * 17u + uint(cell.y) * 23u + uint(seed_offset)) % 13u);
    }
    int edge = cell.x * 12 + cell.y * 2 + int(jitter) * 2;
    uint goal = uint(clamp((front - edge) * 6, 0, 255));
    // Finish the reveal before the host hands presentation back to the window.
    veil = uvec2(front >= 950 ? 255u : min(goal, history.x + 40u), jitter);
}
