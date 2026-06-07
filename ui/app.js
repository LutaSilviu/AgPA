const validationPairs = [
  {
    name: "Manual 100x100 run",
    serial: "/serial.pgm",
    mpi: "/mpi.pgm",
  },
  {
    name: "Random, 1 process",
    serial: "/results/random_np1_serial.pgm",
    mpi: "/results/random_np1_mpi.pgm",
  },
  {
    name: "Glider, 2 processes",
    serial: "/results/glider_np2_serial.pgm",
    mpi: "/results/glider_np2_mpi.pgm",
  },
  {
    name: "Blinker, 4 processes",
    serial: "/results/blinker_np4_serial.pgm",
    mpi: "/results/blinker_np4_mpi.pgm",
  },
  {
    name: "Uneven rows, 4 processes",
    serial: "/results/uneven_np4_serial.pgm",
    mpi: "/results/uneven_np4_mpi.pgm",
  },
];

const previewFiles = [
  "/mpi.pgm",
  "/serial.pgm",
  "/results/random_np1_mpi.pgm",
  "/results/glider_np2_mpi.pgm",
  "/results/blinker_np4_mpi.pgm",
  "/results/uneven_np4_mpi.pgm",
  "/results/final_smoke_mpi.pgm",
];

const elements = {
  refreshButton: document.querySelector("#refreshButton"),
  validationSummary: document.querySelector("#validationSummary"),
  validationList: document.querySelector("#validationList"),
  previewSelect: document.querySelector("#previewSelect"),
  pgmCanvas: document.querySelector("#pgmCanvas"),
  previewMeta: document.querySelector("#previewMeta"),
  serialFileInput: document.querySelector("#serialFileInput"),
  mpiFileInput: document.querySelector("#mpiFileInput"),
  manualStatus: document.querySelector("#manualStatus"),
  strongStatus: document.querySelector("#strongStatus"),
  weakStatus: document.querySelector("#weakStatus"),
  strongTable: document.querySelector("#strongTable"),
  weakTable: document.querySelector("#weakTable"),
  strongChart: document.querySelector("#strongChart"),
  weakChart: document.querySelector("#weakChart"),
};

function setStatus(element, text, kind) {
  element.textContent = text;
  element.className = `status ${kind}`;
}

async function fetchBytes(path) {
  const response = await fetch(`${path}?t=${Date.now()}`);
  if (!response.ok) {
    throw new Error(`${response.status} ${response.statusText}`);
  }
  return new Uint8Array(await response.arrayBuffer());
}

function readToken(bytes, offset) {
  while (offset < bytes.length && bytes[offset] <= 32) {
    offset += 1;
  }

  if (bytes[offset] === 35) {
    while (offset < bytes.length && bytes[offset] !== 10) {
      offset += 1;
    }
    return readToken(bytes, offset);
  }

  const start = offset;
  while (offset < bytes.length && bytes[offset] > 32) {
    offset += 1;
  }

  return {
    token: new TextDecoder().decode(bytes.slice(start, offset)),
    offset,
  };
}

function parsePgm(bytes) {
  let cursor = 0;
  const magic = readToken(bytes, cursor);
  cursor = magic.offset;
  if (magic.token !== "P5") {
    throw new Error("Only binary P5 PGM files are supported");
  }

  const width = readToken(bytes, cursor);
  cursor = width.offset;
  const height = readToken(bytes, cursor);
  cursor = height.offset;
  const max = readToken(bytes, cursor);
  cursor = max.offset;

  if (cursor >= bytes.length || bytes[cursor] > 32) {
    throw new Error("Invalid PGM header separator");
  }
  cursor += 1;

  const parsed = {
    width: Number(width.token),
    height: Number(height.token),
    max: Number(max.token),
    pixels: bytes.slice(cursor),
  };

  if (!Number.isFinite(parsed.width) || !Number.isFinite(parsed.height)) {
    throw new Error("Invalid PGM dimensions");
  }
  if (parsed.pixels.length < parsed.width * parsed.height) {
    throw new Error("PGM pixel payload is shorter than expected");
  }

  return parsed;
}

function bytesEqual(left, right) {
  if (left.length !== right.length) {
    return false;
  }
  for (let index = 0; index < left.length; index += 1) {
    if (left[index] !== right[index]) {
      return false;
    }
  }
  return true;
}

function renderValidationRow(result) {
  const row = document.createElement("div");
  row.className = "check-row";

  const text = document.createElement("div");
  const title = document.createElement("div");
  title.className = "check-title";
  title.textContent = result.name;
  const paths = document.createElement("div");
  paths.className = "check-paths";
  paths.textContent = `${result.serial} vs ${result.mpi}`;
  text.append(title, paths);

  const badge = document.createElement("span");
  if (result.missing) {
    badge.className = "status warn";
    badge.textContent = "Missing";
  } else if (result.equal) {
    badge.className = "status pass";
    badge.textContent = "PASS";
  } else {
    badge.className = "status fail";
    badge.textContent = "FAIL";
  }

  row.append(text, badge);
  return row;
}

async function loadValidation() {
  elements.validationList.textContent = "";
  setStatus(elements.validationSummary, "Loading", "neutral");

  const results = await Promise.all(
    validationPairs.map(async (pair) => {
      try {
        const [serial, mpi] = await Promise.all([
          fetchBytes(pair.serial),
          fetchBytes(pair.mpi),
        ]);
        return {
          ...pair,
          equal: bytesEqual(serial, mpi),
          missing: false,
        };
      } catch (error) {
        return {
          ...pair,
          equal: false,
          missing: true,
          error,
        };
      }
    }),
  );

  results.forEach((result) => {
    elements.validationList.append(renderValidationRow(result));
  });

  const available = results.filter((result) => !result.missing);
  const passed = available.filter((result) => result.equal).length;

  if (available.length === 0) {
    setStatus(elements.validationSummary, "No files", "warn");
  } else if (passed === available.length) {
    setStatus(elements.validationSummary, `${passed}/${available.length} PASS`, "pass");
  } else {
    setStatus(elements.validationSummary, `${passed}/${available.length} PASS`, "fail");
  }
}

function drawPgm(pgm) {
  const canvas = elements.pgmCanvas;
  const context = canvas.getContext("2d");
  canvas.width = pgm.width;
  canvas.height = pgm.height;

  const image = context.createImageData(pgm.width, pgm.height);
  for (let index = 0; index < pgm.width * pgm.height; index += 1) {
    const value = pgm.pixels[index];
    const out = index * 4;
    image.data[out] = value;
    image.data[out + 1] = value;
    image.data[out + 2] = value;
    image.data[out + 3] = 255;
  }
  context.putImageData(image, 0, 0);
}

async function loadPreviewOptions() {
  elements.previewSelect.textContent = "";

  const available = [];
  for (const path of previewFiles) {
    try {
      await fetchBytes(path);
      available.push(path);
    } catch {
      // Missing preview files are expected before scripts are run.
    }
  }

  for (const path of available) {
    const option = document.createElement("option");
    option.value = path;
    option.textContent = path;
    elements.previewSelect.append(option);
  }

  if (available.length === 0) {
    elements.previewMeta.textContent = "No PGM files found yet.";
    return;
  }

  await loadPreview(available[0]);
}

async function loadPreview(path) {
  try {
    const bytes = await fetchBytes(path);
    const pgm = parsePgm(bytes);
    drawPgm(pgm);
    elements.previewMeta.textContent = `${path} | ${pgm.width} x ${pgm.height} | ${bytes.length} bytes`;
  } catch (error) {
    elements.previewMeta.textContent = `${path} could not be loaded: ${error.message}`;
  }
}

function parseCsv(text) {
  const lines = text.trim().split(/\r?\n/).filter(Boolean);
  if (lines.length === 0) {
    return { headers: [], rows: [] };
  }
  const headers = lines[0].split(",");
  const rows = lines.slice(1).map((line) => {
    const values = line.split(",");
    return Object.fromEntries(headers.map((header, index) => [header, values[index] ?? ""]));
  });
  return { headers, rows };
}

async function fetchCsv(path) {
  const response = await fetch(`${path}?t=${Date.now()}`);
  if (!response.ok) {
    throw new Error(`${response.status} ${response.statusText}`);
  }
  return parseCsv(await response.text());
}

function renderTable(container, csv) {
  if (csv.rows.length === 0) {
    container.textContent = "No rows found.";
    return;
  }

  const table = document.createElement("table");
  const head = document.createElement("thead");
  const headRow = document.createElement("tr");
  csv.headers.forEach((header) => {
    const th = document.createElement("th");
    th.textContent = header;
    headRow.append(th);
  });
  head.append(headRow);

  const body = document.createElement("tbody");
  csv.rows.forEach((row) => {
    const tr = document.createElement("tr");
    csv.headers.forEach((header) => {
      const td = document.createElement("td");
      td.textContent = row[header];
      tr.append(td);
    });
    body.append(tr);
  });

  table.append(head, body);
  container.textContent = "";
  container.append(table);
}

function drawChart(canvas, rows, xKey, yKey, label) {
  const context = canvas.getContext("2d");
  const width = canvas.width;
  const height = canvas.height;
  context.clearRect(0, 0, width, height);
  context.fillStyle = "#ffffff";
  context.fillRect(0, 0, width, height);

  const values = rows
    .map((row) => ({
      x: Number(row[xKey]),
      y: Number(row[yKey]),
    }))
    .filter((point) => Number.isFinite(point.x) && Number.isFinite(point.y));

  context.strokeStyle = "#d9e1df";
  context.lineWidth = 1;
  for (let index = 0; index < 5; index += 1) {
    const y = 36 + index * 48;
    context.beginPath();
    context.moveTo(54, y);
    context.lineTo(width - 24, y);
    context.stroke();
  }

  context.fillStyle = "#66736f";
  context.font = "13px Arial";
  context.fillText(label, 18, 22);

  if (values.length === 0) {
    context.fillText("No numeric rows", 54, height / 2);
    return;
  }

  const maxX = Math.max(...values.map((point) => point.x), 1);
  const maxY = Math.max(...values.map((point) => point.y), 0.000001);
  const plotLeft = 54;
  const plotRight = width - 24;
  const plotTop = 36;
  const plotBottom = height - 38;

  context.strokeStyle = "#15201d";
  context.beginPath();
  context.moveTo(plotLeft, plotTop);
  context.lineTo(plotLeft, plotBottom);
  context.lineTo(plotRight, plotBottom);
  context.stroke();

  context.strokeStyle = "#2f6f9f";
  context.lineWidth = 2;
  context.beginPath();
  values.forEach((point, index) => {
    const x = plotLeft + (point.x / maxX) * (plotRight - plotLeft);
    const y = plotBottom - (point.y / maxY) * (plotBottom - plotTop);
    if (index === 0) {
      context.moveTo(x, y);
    } else {
      context.lineTo(x, y);
    }
  });
  context.stroke();

  context.fillStyle = "#116a5b";
  values.forEach((point) => {
    const x = plotLeft + (point.x / maxX) * (plotRight - plotLeft);
    const y = plotBottom - (point.y / maxY) * (plotBottom - plotTop);
    context.beginPath();
    context.arc(x, y, 4, 0, Math.PI * 2);
    context.fill();
  });
}

async function loadCsvPanel(path, statusElement, tableElement, chartElement, xKey, yKey, label) {
  try {
    const csv = await fetchCsv(path);
    renderTable(tableElement, csv);
    drawChart(chartElement, csv.rows, xKey, yKey, label);
    setStatus(statusElement, `${csv.rows.length} rows`, csv.rows.length > 0 ? "pass" : "warn");
  } catch (error) {
    tableElement.textContent = `${path} not available: ${error.message}`;
    drawChart(chartElement, [], xKey, yKey, label);
    setStatus(statusElement, "Missing", "warn");
  }
}

async function compareManualFiles() {
  const serial = elements.serialFileInput.files[0];
  const mpi = elements.mpiFileInput.files[0];
  if (!serial || !mpi) {
    setStatus(elements.manualStatus, "Waiting", "neutral");
    return;
  }

  const [serialBytes, mpiBytes] = await Promise.all([
    serial.arrayBuffer(),
    mpi.arrayBuffer(),
  ]);
  const equal = bytesEqual(new Uint8Array(serialBytes), new Uint8Array(mpiBytes));
  setStatus(elements.manualStatus, equal ? "PASS" : "FAIL", equal ? "pass" : "fail");
}

async function refreshDashboard() {
  await Promise.all([
    loadValidation(),
    loadPreviewOptions(),
    loadCsvPanel(
      "/results/strong_scaling.csv",
      elements.strongStatus,
      elements.strongTable,
      elements.strongChart,
      "processes",
      "speedup",
      "Strong scaling speedup",
    ),
    loadCsvPanel(
      "/results/weak_scaling.csv",
      elements.weakStatus,
      elements.weakTable,
      elements.weakChart,
      "processes",
      "total_time",
      "Weak scaling total_time",
    ),
  ]);
}

elements.refreshButton.addEventListener("click", refreshDashboard);
elements.previewSelect.addEventListener("change", (event) => loadPreview(event.target.value));
elements.serialFileInput.addEventListener("change", compareManualFiles);
elements.mpiFileInput.addEventListener("change", compareManualFiles);

refreshDashboard();
