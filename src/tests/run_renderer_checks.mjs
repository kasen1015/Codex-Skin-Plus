import fs from "node:fs/promises";
import path from "node:path";
import assert from "node:assert/strict";
import { fileURLToPath } from "node:url";
import { runRendererRuntimeTest, runRendererIntegrationTest, runRendererPerformanceTest } from "./renderer-runtime.test.mjs";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../vendor/dreamskin");
const windows = path.join(root, "windows/assets");
await runRendererRuntimeTest(windows);
await runRendererIntegrationTest(windows);
await runRendererPerformanceTest(windows);

// Windows 版本只允许替换构建时注入的选择器数据，行为须与原始模板一致。
const canonical = (await fs.readFile(path.join(root, "runtime/renderer-inject.js"), "utf8")).replaceAll("\r\n", "\n");
const built = (await fs.readFile(path.join(windows, "renderer-inject.js"), "utf8")).replaceAll("\r\n", "\n");
const normalized = built.replace(/const SELECTOR_CONTRACT = [^\n]+;/, "const SELECTOR_CONTRACT = __DREAM_SKIN_SELECTORS_JSON__;")
  .replace(/const CSS_PREDICATES = [^\n]+/, "const CSS_PREDICATES = __DREAM_SKIN_CSS_PREDICATES_JSON__");
assert.equal(normalized, canonical, "两份注入器的运行语义未保持同步");
console.log("通过：原始模板与 Windows 注入器语义同步");
