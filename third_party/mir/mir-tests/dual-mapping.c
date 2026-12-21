/* Exercise MIR's default dual-mapped JIT allocator.  Build with
   -DMIR_DUAL_MAPPING on Linux/Android. */
#include "mir.h"
#include "mir-gen.h"

#ifndef MIR_DUAL_MAPPING
#error "dual-mapping test must be compiled with MIR_DUAL_MAPPING"
#endif

int main (void) {
  MIR_context_t ctx = MIR_init ();
  MIR_module_t module = MIR_new_module (ctx, "dual_mapping_test");
  MIR_type_t result_type = MIR_T_I64;
  MIR_item_t func = MIR_new_func (ctx, "answer", 1, &result_type, 0);
  int64_t (*answer) (void);

  MIR_append_insn (ctx, func, MIR_new_ret_insn (ctx, 1, MIR_new_int_op (ctx, 42)));
  MIR_finish_func (ctx);
  MIR_finish_module (ctx);
  MIR_load_module (ctx, module);
  MIR_gen_init (ctx);
  MIR_link (ctx, MIR_set_gen_interface, NULL);
  answer = (int64_t (*) (void)) MIR_gen (ctx, func);
  if (answer == NULL || answer () != 42) {
    fprintf (stderr, "dual mapping: generated function failed\n");
    MIR_gen_finish (ctx);
    MIR_finish (ctx);
    return 1;
  }
  MIR_gen_finish (ctx);
  MIR_finish (ctx);
  puts ("dual mapping: PASS");
  return 0;
}
