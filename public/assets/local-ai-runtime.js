// Single same-origin runtime. No CDN fallback.
let runtime;
export function loadLocalAI() {
  if (!runtime) runtime = (async () => {
    const base = '/models/runtime/transformers-3.7.6-ort-1.22.0-dev.20250409-89f8206ba4/';
    const response = await fetch(base + 'minivr-manifest.json', {cache:'no-store'});
    if (!response.ok || !(await response.json()).status?.ready)
      throw Error('Библиотеки ИИ не установлены. Админка → Нейросети → Transformers.js + ONNX Runtime → Скачать на сервер.');
    // Check same-origin runtime assets before ONNX attempts a dynamic import.
    // A wrong MIME type or an HTML 404 page otherwise appears as a vague
    // "Failed to fetch dynamically imported module" backend error.
    const baseUrl = () => new URL(base, location.origin);
    async function checkAsset(name, mimePattern) {
      const asset = await fetch(base + name, {method:'HEAD', cache:'no-store'});
      if (!asset.ok) throw Error('Локальный ONNX-файл ' + name + ' недоступен: HTTP ' + asset.status + '. Переустановите Transformers.js + ONNX Runtime в разделе «Нейросети».');
      const mime = (asset.headers.get('content-type') || '').split(';')[0].trim().toLowerCase();
      if (!mimePattern.test(mime)) throw Error('Сервер отдаёт ' + name + ' с MIME-типом ' + (mime || 'не указан') + '. Для .mjs нужен application/javascript, для .wasm — application/wasm. Проверьте AddType в корневом .htaccess и конфигурацию веб-сервера.');
    }
    await checkAsset('ort-wasm-simd-threaded.jsep.mjs', /^(application|text)\/(javascript|ecmascript)$/);
    await checkAsset('ort-wasm-simd-threaded.jsep.wasm', /^application\/wasm$/);
    const module = await import(base + 'transformers.min.js?v=2');
    const {env} = module;
    env.allowLocalModels = true;
    env.allowRemoteModels = false;
    env.localModelPath = '/models/';
    env.useBrowserCache = true;
    const wasm = env.backends.onnx.wasm;
    wasm.wasmPaths = {
      mjs: new URL('ort-wasm-simd-threaded.jsep.mjs', baseUrl()).href,
      wasm: new URL('ort-wasm-simd-threaded.jsep.wasm', baseUrl()).href,
    };
    wasm.numThreads = crossOriginIsolated ? Math.min(4, navigator.hardwareConcurrency || 1) : 1;
    return module;
  })().catch(error => { runtime = null; throw error; });
  return runtime;
}
