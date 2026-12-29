Razor GPU recorder (test builds only)

razor.cpp and razor.h are unchanged copies of razor/recorder/ in psp2-tooling
(/Users/jamal/Downloads/vita-setup/psp2-tooling, commit 4fd0a2ee078fa6033d51410d55239b9feb174bea, 2026-10-30).
tools/razor/SceGpuEs4User.yml is the same tree's stub description for SGXGetMiscInfo (VitaSDK has no stub);
CMake generates libSceGpuEs4User_stub.a from it with vita-libs-gen into <build>/razor_stubs.

Build: tools/ov/ov_build.sh NAME dev TAG -DSA2V_RAZOR=ON (default OFF: nothing here is compiled or linked).

run.cfg (one line; razor.h lists the options):
  live metrics: razor=live=ux0:data/sa2v/gpu.rzlv,group=1,start=1800,frames=120
  snapshot:     razor=capture=ux0:data/sa2v/frame.sgx,capture-frame=1800
start= / capture-frame= count presented frames (sceGxmPadHeartbeat). A snapshot pauses the GPU: not in a measured run.
Snapshots need ur0:data/librazorcapture_es4.suprx (fSELF); live metrics need pamgr (retail-cp).
Recorder status: ux0:data/sa2v/razor.log.

Decode on the Mac:
  python3 razor/rzlv.py gpu.rzlv --csv gpu-jobs.csv --trace gpu.json      (gpu.json: ui.perfetto.dev)
  python3 razor/sgx_capture.py frame.sgx --json frame.json --extract-programs programs
