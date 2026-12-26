// Runs the static constructors, in priority order. link.ld collects them, because the toolkit's own
// script leaves out sections with a priority. Adapted from the MIT-licensed OrbisFox start-up code.
extern "C" {
using Initializer = void (*)();
extern Initializer __orbeats_initializers_start[];
extern Initializer __orbeats_initializers_end[];
void orbeats_startup() {
    for (Initializer* p = __orbeats_initializers_start; p != __orbeats_initializers_end; ++p) (*p)();
}
}
asm(".pushsection .orbeats.startup_entry,\"aw\",@init_array\n.p2align 3\n.quad orbeats_startup\n.popsection\n");
