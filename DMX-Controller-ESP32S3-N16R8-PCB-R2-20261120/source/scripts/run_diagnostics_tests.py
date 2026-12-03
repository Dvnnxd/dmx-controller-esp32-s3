"""Run portable C++ diagnostics and controller regression tests; never uploads.

Usage: py scripts/run_diagnostics_tests.py --compiler <g++/clang++/zig.exe>
Compiler must already be installed. This runner does not download tools.
"""
from pathlib import Path
import argparse, os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser()
parser.add_argument('--compiler',required=True)
args=parser.parse_args()
compiler=[args.compiler]+(['c++'] if Path(args.compiler).stem.lower()=='zig' else [])
env=os.environ.copy()
env['ZIG_GLOBAL_CACHE_DIR']=str(Path(tempfile.gettempdir())/'dmx-diag-zig-cache')
env['ZIG_LOCAL_CACHE_DIR']=str(Path(tempfile.gettempdir())/'dmx-diag-zig-local-cache')
output=root/'.pio'/'diagnostics-tests';output.mkdir(parents=True,exist_ok=True)
common=['-std=c++17','-Wall','-Wextra','-I.','-Itests/regression']
subprocess.run(['node','tests/custom_channels_ui_test.js'],cwd=root,check=True)
targets=[
 ('custom_channels',['scene_model.cpp','scene_store.cpp','universal_model.cpp','tests/custom_channels_test.cpp'],['-DSCENE_HOST_TEST']),
 ('core',['diagnostics_core.cpp','tests/diagnostics_core_test.cpp'],[]),
 ('runtime',['diagnostics_runtime.cpp','diagnostics_core.cpp','scene_engine.cpp','scene_model.cpp','scene_store.cpp','universal_model.cpp','tests/diagnostics_runtime_test.cpp'],['-DSCENE_HOST_TEST','-DARTNET_WIFI_HOST_TEST','-Itests/runtimehost','-Itests/nethost']),
 ('artnet',['dmx_controller.cpp','lan_controller.cpp','artnet_protocol.cpp','diagnostics_runtime.cpp','diagnostics_core.cpp','tests/artnet_diagnostics_support.cpp','tests/regression/artnet_transport_test.cpp'],['-DARTNET_WIFI_HOST_TEST','-DPCB_PIN_HOST_TEST','-Itests/runtimehost','-Itests/nethost']),
 ('scene',['scene_engine.cpp','scene_model.cpp','scene_store.cpp','universal_model.cpp','diagnostics_core.cpp','tests/diagnostics_hooks_fake.cpp','tests/regression/scene_engine_test.cpp'],['-DSCENE_HOST_TEST']),
 ('nodes',['node_manager.cpp','node_protocol.cpp','node_store.cpp','diagnostics_core.cpp','tests/diagnostics_hooks_fake.cpp','tests/regression/node_manager_test.cpp'],[]),
 ('storage',['sd_scene_store.cpp','scene_engine.cpp','scene_model.cpp','scene_store.cpp','universal_model.cpp','diagnostics_core.cpp','tests/diagnostics_hooks_fake.cpp','tests/regression/sd_scene_storage_test.cpp'],['-Itests/sdhost','-Itests/scenehost']),
]
for name,sources,flags in targets:
    executable=output/(name+('.exe' if os.name=='nt' else ''))
    subprocess.run(compiler+common+flags+sources+['-o',str(executable)],cwd=root,env=env,check=True)
    extra=['tests/report_fixture.json'] if name=='core' else []
    subprocess.run([str(executable)]+extra,cwd=root,env=env,check=True)
subprocess.run(['node','tests/diagnostics_ui_test.js'],cwd=root,check=True)
print('All diagnostics and controller regression tests passed; firmware not uploaded.')
