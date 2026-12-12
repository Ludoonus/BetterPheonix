// SPDX-License-Identifier: Apache-2.0
import { toolHashes } from "./integrity.mjs";
import { readFile, writeFile } from "node:fs/promises";

// Keep each literal below MSVC's 16 KiB limit. Generated into the staging
// object directory, so no package manager or compiler is needed at runtime.
export async function embedVencordTools(output) {
  const expected = await readFile(new URL("SHA256SUMS", import.meta.url), "utf8");
  if (expected.replaceAll("\r\n", "\n") !== await toolHashes())
    throw Error("Rebuild the embedded importer after changing host modules. See docs/VENCORD_COMPAT.md.");
  let header = "#pragma once\n#include <string>\nnamespace bp::vencord {\n";
  for (const kind of ["compiler", "host"]) {
    const source = (await readFile(new URL(kind + ".min.js", import.meta.url), "utf8")).replaceAll("\r\n", "\n");
    if (source.includes(')bpjs"') || /[^\x01-\x7f]/.test(source)) throw Error("Unexpected bundle encoding");
    header += "inline std::string " + kind + "Code() {\nstd::string s;\ns.reserve(" + source.length + ");\n";
    for (let i = 0; i < source.length; i += 12000)
      header += 's.append(R"bpjs(' + source.slice(i, i+12000) + ')bpjs");\n';
    header += "return s;\n}\n";
  }
  const assets = JSON.parse(await readFile(new URL("assets.json", import.meta.url), "utf8"));
  const allowed = assets.filter(a => a.sprite).map(a => "name == L" + JSON.stringify(a.sprite));
  header += "inline bool registeredSprite(const std::wstring& name) { return " + allowed.join(" || ") + "; }\n";
  await writeFile(output, header + "}\n");
}
