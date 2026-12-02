const elements = {
  connectionDot: document.querySelector("#connectionDot"),
  connectionText: document.querySelector("#connectionText"),
  connectedValue: document.querySelector("#connectedValue"),
  sensorValue: document.querySelector("#sensorValue"),
  staleValue: document.querySelector("#staleValue"),
  temperatureValue: document.querySelector("#temperatureValue"),
  humidityValue: document.querySelector("#humidityValue"),
  temperatureMeta: document.querySelector("#temperatureMeta"),
  humidityMeta: document.querySelector("#humidityMeta"),
  sampleCount: document.querySelector("#sampleCount"),
  chart: document.querySelector("#historyChart"),
  emptyChart: document.querySelector("#emptyChart"),
  syncMessage: document.querySelector("#syncMessage"),
  syncEvidence: document.querySelector("#syncEvidence"),
  syncButton: document.querySelector("#syncButton"),
  portValue: document.querySelector("#portValue"),
  sequenceValue: document.querySelector("#sequenceValue"),
  ackValue: document.querySelector("#ackValue"),
  lastValidValue: document.querySelector("#lastValidValue"),
  lastMessageValue: document.querySelector("#lastMessageValue"),
  serverTimeValue: document.querySelector("#serverTimeValue"),
};

let latestData = null;
let refreshTimer = null;

function formatTime(value) {
  if (!value) return "--";
  const date = new Date(value);
  if (Number.isNaN(date.getTime())) return value;
  return date.toLocaleString("zh-CN", { hour12: false });
}

function setState(element, text, className) {
  element.textContent = text;
  element.classList.remove("state-ok", "state-error", "state-warn");
  if (className) element.classList.add(className);
}

function renderSync(sync) {
  const state = sync?.state || "idle";
  const busy = state === "pending" || state === "running";
  elements.syncButton.disabled = busy || !latestData?.connected;
  elements.syncMessage.textContent = sync?.message || "尚未请求校时";

  if (state === "success") {
    elements.syncMessage.className = "message state-ok";
    elements.syncEvidence.textContent = "本次实际日期包已收到 TIME,OK。";
  } else if (state === "failed") {
    elements.syncMessage.className = "message state-error";
    elements.syncEvidence.textContent = "请检查探测、补齐、设备日志和串口连接。";
  } else if (busy) {
    elements.syncMessage.className = "message state-warn";
    elements.syncEvidence.textContent = "HTTP 请求已受理，正在等待实际日期包确认。";
  } else {
    elements.syncMessage.className = "message";
    elements.syncEvidence.textContent = "只有实际日期包收到 TIME,OK 才显示成功。";
  }
}

function drawChart(history) {
  const canvas = elements.chart;
  const bounds = canvas.getBoundingClientRect();
  const ratio = window.devicePixelRatio || 1;
  canvas.width = Math.max(320, Math.round(bounds.width * ratio));
  canvas.height = Math.max(180, Math.round(bounds.height * ratio));
  const context = canvas.getContext("2d");
  const width = canvas.width;
  const height = canvas.height;
  const pad = 28 * ratio;
  context.clearRect(0, 0, width, height);

  if (!history.length) {
    elements.emptyChart.hidden = false;
    return;
  }
  elements.emptyChart.hidden = true;

  const temperatures = history.map((item) => item.temperature);
  const humidities = history.map((item) => item.humidity);
  const values = temperatures.concat(humidities);
  let min = Math.min(...values);
  let max = Math.max(...values);
  if (max - min < 2) {
    min -= 1;
    max += 1;
  }

  context.strokeStyle = "rgba(154, 190, 235, 0.18)";
  context.lineWidth = ratio;
  for (let i = 0; i <= 4; i += 1) {
    const y = pad + ((height - pad * 2) * i) / 4;
    context.beginPath();
    context.moveTo(pad, y);
    context.lineTo(width - pad, y);
    context.stroke();
  }

  function line(series, color) {
    context.beginPath();
    context.lineWidth = 2.5 * ratio;
    context.lineJoin = "round";
    context.lineCap = "round";
    context.strokeStyle = color;
    series.forEach((value, index) => {
      const x = series.length === 1
        ? width / 2
        : pad + ((width - pad * 2) * index) / (series.length - 1);
      const y = height - pad - ((value - min) / (max - min)) * (height - pad * 2);
      if (index === 0) context.moveTo(x, y);
      else context.lineTo(x, y);
    });
    context.stroke();
  }

  line(temperatures, "#ff7d67");
  line(humidities, "#46d6d0");
}

function render(data) {
  latestData = data;
  elements.connectionDot.className = data.connected ? "dot online" : "dot offline";
  elements.connectionText.textContent = data.connected ? "开发板串口已连接" : "等待开发板串口";
  setState(elements.connectedValue, data.connected ? "已连接" : "未连接",
    data.connected ? "state-ok" : "state-error");

  const sensorText = data.sensor_status === "OK"
    ? "正常"
    : data.sensor_status === "ERR"
      ? `错误 ${data.dht_error ?? ""}`.trim()
      : "等待数据";
  setState(elements.sensorValue, sensorText,
    data.sensor_status === "OK" ? "state-ok"
      : data.sensor_status === "ERR" ? "state-error" : "state-warn");

  if (!data.last_sample) {
    setState(elements.staleValue, "尚无有效样本", "state-warn");
  } else if (data.stale) {
    setState(elements.staleValue, "已过期", "state-error");
  } else {
    setState(elements.staleValue, `${data.age_seconds.toFixed(1)} 秒`, "state-ok");
  }

  const sample = data.last_sample;
  elements.temperatureValue.textContent = sample ? sample.temperature.toFixed(1) : "--.-";
  elements.humidityValue.textContent = sample ? sample.humidity.toFixed(1) : "--.-";
  elements.temperatureMeta.textContent = sample
    ? `接收于 ${formatTime(sample.received_at)}`
    : "等待有效样本";
  elements.humidityMeta.textContent = data.stale
    ? "保留最后有效读数，但数据已过期"
    : "仅有效 ENV 样本会更新此数值";

  elements.sampleCount.textContent = `${data.history.length} 条`;
  elements.sequenceValue.textContent = sample ? sample.sequence : "--";
  elements.ackValue.textContent = data.ack_count ?? "--";
  elements.portValue.textContent = data.port || "--";
  elements.lastValidValue.textContent = formatTime(data.last_valid_at);
  elements.lastMessageValue.textContent = formatTime(data.last_message_at);
  elements.serverTimeValue.textContent = formatTime(data.server_time);
  renderSync(data.sync);
  drawChart(data.history);
}

async function refresh() {
  try {
    const response = await fetch("/api/data", { cache: "no-store" });
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    render(await response.json());
  } catch (error) {
    elements.connectionDot.className = "dot offline";
    elements.connectionText.textContent = "电脑服务无响应";
    elements.connectedValue.textContent = "服务异常";
  }

  const busy = latestData?.sync?.state === "pending" || latestData?.sync?.state === "running";
  clearTimeout(refreshTimer);
  refreshTimer = setTimeout(refresh, busy ? 300 : 1000);
}

elements.syncButton.addEventListener("click", async () => {
  elements.syncButton.disabled = true;
  elements.syncMessage.textContent = "正在提交校时请求";
  try {
    const response = await fetch("/api/sync", { method: "POST" });
    const payload = await response.json();
    if (response.status === 202) {
      elements.syncMessage.textContent = "请求已排队，等待实际日期包确认";
    } else {
      elements.syncMessage.textContent = payload.reason || "校时请求未被接受";
    }
  } catch (error) {
    elements.syncMessage.textContent = `校时请求失败：${error.message}`;
  }
  await refresh();
});

window.addEventListener("resize", () => {
  if (latestData) drawChart(latestData.history);
});

refresh();
