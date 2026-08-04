// CMavsdk is a headers-only target: the implementation lives in libcmavsdk,
// which is either linked from a locally built c/ tree or supplied as a
// prebuilt XCFramework. SwiftPM nonetheless requires at least one source file
// for a C target, hence this otherwise pointless translation unit.
extern const int cmavsdk_module_shim;
const int cmavsdk_module_shim = 0;
