#pragma once

/// <summary>从当前宠物精灵表截取静止首帧；只在素材变化时运行，不截图或驱动动画。</summary>
static constexpr const char* PetPreviewFunction = R"PETPREVIEW((sprite => new Promise(resolve => {
    if (!sprite || !Number.isInteger(sprite.columns) || !Number.isInteger(sprite.rows) ||
        sprite.columns < 1 || sprite.columns > 32 || sprite.rows < 1 || sprite.rows > 32) return resolve('');
    let image = new Image();
    const finish = value => {
        clearTimeout(timer);
        image.onload = image.onerror = null;
        image.src = '';
        image = null;
        resolve(value);
    };
    const timer = setTimeout(() => finish(''), 2000);
    image.onerror = () => finish('');
    image.onload = () => {
        try {
            const width = image.naturalWidth / sprite.columns, height = image.naturalHeight / sprite.rows;
            if (width < 1 || height < 1) return finish('');
            const scale = Math.min(1, 104 / Math.max(width, height));
            const canvas = document.createElement('canvas');
            canvas.width = Math.max(1, Math.round(width * scale));
            canvas.height = Math.max(1, Math.round(height * scale));
            canvas.getContext('2d').drawImage(image, 0, 0, width, height, 0, 0, canvas.width, canvas.height);
            const result = canvas.toDataURL('image/png');
            // 管道响应还有连接与主题状态，缩略图须给它们留出空间。
            finish(result.length <= 48000 ? result : '');
        } catch (_) { finish(''); }
    };
    image.src = sprite.url;
})))PETPREVIEW";
