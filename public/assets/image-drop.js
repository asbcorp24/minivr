(() => {
  'use strict';
  for (const zone of document.querySelectorAll('[data-image-drop]')) {
    const input = zone.querySelector('input[type=file]');
    const status = zone.querySelector('[data-drop-status]');
    if (!input || !status) continue;
    const update = () => {
      const file = input.files[0];
      status.textContent = file ? file.name + ' · ' + (file.size / 1048576).toFixed(2) + ' МБ' : 'Перетащите JPG, PNG или WEBP сюда';
    };
    input.addEventListener('change', update);
    input.form?.addEventListener('reset', () => setTimeout(update, 0));
    zone.addEventListener('dragover', e => {
      if (!Array.from(e.dataTransfer.types).includes('Files')) return;
      e.preventDefault(); e.dataTransfer.dropEffect = 'copy'; zone.classList.add('drag-active');
    });
    zone.addEventListener('dragleave', e => { if (!zone.contains(e.relatedTarget)) zone.classList.remove('drag-active'); });
    zone.addEventListener('drop', e => {
      e.preventDefault(); zone.classList.remove('drag-active');
      if (input.disabled) return;
      const files = e.dataTransfer.files;
      if (files.length !== 1 || !/\.(jpe?g|png|webp)$/i.test(files[0].name)) {
        status.textContent = 'Выберите одно изображение JPG, PNG или WEBP'; return;
      }
      try {
        const transfer = new DataTransfer(); transfer.items.add(files[0]);
        input.files = transfer.files;
        input.dispatchEvent(new Event('change', {bubbles:true}));
      } catch (_) { status.textContent = 'Перетаскивание недоступно. Используйте выбор файла.'; }
    });
    update();
  }
})();
