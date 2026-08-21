import { defineConfig } from "vite";
import { builtinModules } from "node:module";
import { resolve } from "node:path";

const external = [
  "electron",
  ...builtinModules,
  ...builtinModules.map((module) => `node:${module}`),
];

export default defineConfig({
  build: {
    outDir: "dist-electron",
    emptyOutDir: false,
    lib: {
      entry: resolve(process.cwd(), "src/preload/preload.ts"),
      formats: ["cjs"],
      fileName: () => "preload.cjs",
    },
    rollupOptions: { external },
  },
});
