// SPDX-License-Identifier: Apache-2.0
import { assetBytes, toolHashes } from "./integrity.mjs";
import { readFile, writeFile } from "node:fs/promises";

// Keep each literal below MSVC's 16 KiB limit. Generated into the staging
// object directory, so no package manager or compiler is needed at runtime.
export async function embedVencordTools(output) {
  const expected = await readFile(new URL("SHA256SUMS", import.meta.url), "utf8");
  if (expected.replaceAll("\r\n", "\n") !== await toolHashes())
    throw Error("Rebuild the embedded importer after changing host modules. See docs/VENCORD_COMPAT.md.");
  let header = "#pragma once\n#include <string>\n#include <string_view>\nnamespace bp::vencord {\n";
  for (const kind of ["compiler", "host"]) {
    const source = (await readFile(new URL(kind + ".min.js", import.meta.url), "utf8")).replaceAll("\r\n", "\n");
    if (source.includes(')bpjs"') || /[^\x01-\x7f]/.test(source)) throw Error("Unexpected bundle encoding");
    header += "inline std::string " + kind + "Code() {\nstd::string s;\ns.reserve(" + source.length + ");\n";
    for (let i = 0; i < source.length; i += 12000)
      header += 's.append(R"bpjs(' + source.slice(i, i+12000) + ')bpjs");\n';
    header += "return s;\n}\n";
  }
  const assets = JSON.parse(await readFile(new URL("assets.json", import.meta.url), "utf8"));
  header += "inline std::string_view cachedText(std::string_view url) {\n";
  for (const item of assets.filter(a => a.text)) {
    const source = await assetBytes(item);
    const codes = Array.from(source, b => "\\x" + b.toString(16).padStart(2,"0")).join("");
    if (source.length > 16000) throw Error("Split large offline resources before embedding.");
    header += "if (url == " + JSON.stringify(item.url) + ") return \"" + codes + "\";\n";
  }
  header += "return {};\n}\ninline std::wstring cachedSprite(std::string_view source) {\n";
  for (const item of assets.filter(a => a.sprite))
    header += "if (source.find(" + JSON.stringify(item.url) + ") != source.npos) return L" + JSON.stringify(item.sprite) + ";\n";
  header += "return {};\n}\n";
  const allowed = assets.filter(a => a.sprite).map(a => "name == L" + JSON.stringify(a.sprite));
  header += "inline bool registeredSprite(const std::wstring& name) { return " + allowed.join(" || ") + "; }\n";
  await writeFile(output, header + "}\n");
}
