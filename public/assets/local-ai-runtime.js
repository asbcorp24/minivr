// Single same-origin runtime. No CDN fallback.
let runtime;
export function loadLocalAI() {
  if (!runtime) runtime = (async () => {
    const base = '/models/runtime/transformers-3.7.6/';
    const response = await fetch(base + 'minivr-manifest.json', {cache:'no-store'});
    if (!response.ok || !(await response.json()).status?.ready)
      throw Error('Библиотеки ИИ не установлены. Админка → Нейросети → Transformers.js + ONNX Runtime → Скачать на сервер.');
    const module = await import(base + 'transformers.min.js');
    const {env} = module;
    env.allowLocalModels = true;
    env.allowRemoteModels = false;
    env.localModelPath = '/models/';
    env.useBrowserCache = true;
    const wasm = env.backends.onnx.wasm;
    wasm.wasmPaths = new URL(base, location.origin).href;
    wasm.numThreads = crossOriginIsolated ? Math.min(4, navigator.hardwareConcurrency || 1) : 1;
    return module;
  })().catch(error => { runtime = null; throw error; });
  return runtime;
}
