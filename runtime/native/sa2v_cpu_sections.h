#ifndef SA2V_CPU_SECTIONS_H
#define SA2V_CPU_SECTIONS_H

/* Optional inclusive timings of the stage loop and its major passes. No per-object clocks. */
extern int sa2v_cpu_sections;
int sa2v_cpu_sections_line(char *buf, int cap);
void sa2v_cpu_objects_snapshot(unsigned *calls, unsigned *us);
void sa2v_cpu_display_snapshot(unsigned *calls, unsigned *us);
void sa2v_cpu_sections_snapshot(unsigned us[5]);   /* cumulative us: stage, objects, coll 0x486190, coll 0x48BE80, display */   /* DISPLAY roots 0x4704B0/0x470840 (sa2v_cpu_display.c) */

#endif
