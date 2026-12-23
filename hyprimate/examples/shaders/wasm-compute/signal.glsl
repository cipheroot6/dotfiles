void kernel(ivec3 id, inout float output0) {
    output0 = hc_read_signal(0) + gain;
}
