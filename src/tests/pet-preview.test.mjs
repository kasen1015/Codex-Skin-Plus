import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
import vm from 'node:vm';

const header = await fs.readFile(new URL('../pet_preview.hpp', import.meta.url), 'utf8');
const source = header.match(/R"PETPREVIEW\(([\s\S]*?)\)PETPREVIEW";/)?.[1];
assert.ok(source, '没有找到正式预览脚本');

// 模拟解码后的精灵表，核对首帧裁切、尺寸上限及读取失败时的资源释放。
async function render(sprite, options = {}) {
    const images = [], draws = [], canvases = [];
    const context = {
        Image: class {
            constructor() { this.naturalWidth = options.width || 1536; this.naturalHeight = options.height || 2288; images.push(this); }
            set src(value) {
                this.value = value;
                if (value) queueMicrotask(() => options.failed ? this.onerror?.() : this.onload?.());
            }
        },
        document: { createElement(tag) {
            assert.equal(tag, 'canvas');
            const canvas = { getContext: () => ({ drawImage: (...args) => draws.push(args) }),
                toDataURL: () => {
                    if (options.tainted) throw Error('跨域图片');
                    return 'data:image/png;base64,' + (options.large ? 'A'.repeat(48000) : 'AA==');
                } };
            canvases.push(canvas); return canvas;
        } },
        setTimeout, clearTimeout, queueMicrotask
    };
    const data = await vm.runInNewContext(source, context)(sprite);
    for (const image of images) {
        assert.equal(image.onload, null, '读取结束后仍持有图片回调');
        assert.equal(image.onerror, null, '读取结束后仍持有错误回调');
        assert.equal(image.value, '', '读取结束后未释放原精灵表');
    }
    return { data, draws, canvases };
}
const builtin = await render({ url: 'app://-/assets/seedy.webp', columns: 8, rows: 11 });
assert.ok(builtin.data.startsWith('data:image/png;base64,'));
assert.deepEqual(builtin.draws[0].slice(1), [0, 0, 192, 208, 0, 0, 96, 104], '内置宠物首帧裁切错误');
const custom = await render({ url: 'app://-/custom/罗小黑.webp', columns: 8, rows: 9 }, { height: 1872 });
assert.deepEqual(custom.draws[0].slice(1), [0, 0, 192, 208, 0, 0, 96, 104], '导入宠物被固定按十一行裁切');
for (const options of [{ failed: true }, { tainted: true }, { large: true }]) {
    assert.equal((await render({ url: 'app://-/assets/pet.webp', columns: 8, rows: 11 }, options)).data, '');
}
assert.equal((await render({ url: 'app://-/assets/pet.webp', columns: 0, rows: 11 })).data, '');
console.log('通过：内置及导入宠物首帧、缩略图上限、异常回退与图片释放');
