(function () {
  "use strict";

  const api = window.HvReport = window.HvReport || {};

  function csvSplit(line) {
    // Small RFC4180-style splitter for the suite's own CSV output. It handles
    // quoted commas and doubled quotes without pulling in a build step.
    const cells = [];
    let cell = "";
    let quote = false;
    for (let i = 0; i < line.length; ++i) {
      const ch = line[i];
      if (quote && ch === "\"" && line[i + 1] === "\"") {
        cell += "\"";
        ++i;
      } else if (ch === "\"") {
        quote = !quote;
      } else if (ch === "," && !quote) {
        cells.push(cell);
        cell = "";
      } else {
        cell += ch;
      }
    }
    cells.push(cell);
    return cells;
  }

  function parseCsv(text, fileName) {
    /*
     * CSV support keeps older/quick captures useful in the report viewer. JSON
     * remains richer, but both formats normalize into the same run/result model.
     */
    const lines = text.replace(/\r\n/g, "\n").replace(/\r/g, "\n").split("\n").filter(Boolean);
    if (lines.length < 2) {
      throw new Error("CSV has no result rows");
    }

    const headers = csvSplit(lines[0]).map((h) => h.trim());
    const headerIndex = new Map(headers.map((h, i) => [h, i]));
    const getCell = (row, name) => row[headerIndex.get(name)] || "";
    const results = [];
    let phase = "csv";

    for (const line of lines.slice(1)) {
      const row = csvSplit(line);
      phase = getCell(row, "phase") || phase;
      const result = {
        category: getCell(row, "category"),
        name: getCell(row, "name"),
        status: getCell(row, "status"),
        value: getCell(row, "value"),
        detail: getCell(row, "detail")
      };

      const detected = getCell(row, "detected");
      if (detected !== "") {
        result.detected = detected === "true" || detected === "1";
      }

      const stats = {};
      for (const key of ["count", "min", "p50", "p95", "p99", "max", "mean"]) {
        const raw = getCell(row, key);
        if (raw !== "") {
          stats[key] = Number(raw);
        }
      }
      if (Object.keys(stats).length > 0) {
        result.stats = stats;
      }
      results.push(result);
    }

    return { schema: 1, phase, source: fileName, results };
  }

  function normalizeRun(raw, source, index) {
    /*
     * Normalize sparse or older artifacts before rendering. The viewer should
     * fail only on unreadable files, not on a missing optional metadata field.
     */
    const run = {
      id: String(index),
      source,
      phase: raw.phase || "unspecified",
      samples: raw.samples ?? "",
      warmup: raw.warmup ?? "",
      includePrivileged: Boolean(raw.includePrivileged),
      queryPhantom: Boolean(raw.queryPhantom),
      queryKernelProbe: Boolean(raw.queryKernelProbe),
      results: Array.isArray(raw.results) ? raw.results : []
    };

    for (const result of run.results) {
      result.category = result.category || "uncategorized";
      result.name = result.name || "unnamed";
      result.status = result.status || "ok";
      result.value = result.value ?? "";
      result.detail = result.detail ?? "";
    }
    return run;
  }

  async function parseFile(file, index) {
    const text = await file.text();
    const raw = file.name.toLowerCase().endsWith(".csv")
      ? parseCsv(text, file.name)
      : JSON.parse(text);
    return normalizeRun(raw, file.name, index);
  }

  api.parseFile = parseFile;
})();
