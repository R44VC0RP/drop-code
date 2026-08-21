import { defineConfig } from "vite";
import { builtinModules } from "node:module";
import { resolve } from "node:path";

const external = [
  "electron",
  "node-pty",
  ...builtinModules,
  ...builtinModules.map((module) => `node:${module}`),
];

export default defineConfig({
  build: {
    outDir: "dist-electron",
    emptyOutDir: true,
    lib: {
      entry: resolve(process.cwd(), "src/main/main.ts"),
      formats: ["cjs"],
      fileName: () => "main.cjs",
    },
    rollupOptions: { external },
  },
});
