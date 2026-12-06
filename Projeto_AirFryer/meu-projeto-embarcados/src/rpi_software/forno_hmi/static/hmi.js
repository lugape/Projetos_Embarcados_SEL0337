// HMI web do Forno Inteligente — sem bibliotecas externas (funciona sem internet).
"use strict";
const $ = (id) => document.getElementById(id);
const hist = [];           // {t, temp, sp, pot, estado}
let ultimoT = 0;
let token = null;
try { token = localStorage.getItem("forno_token"); } catch (e) { /* armazenamento indisponível */ }

function mmss(s) {
  s = Math.max(0, Math.round(s || 0));
  return String(Math.floor(s / 60)).padStart(2, "0") + ":" + String(s % 60).padStart(2, "0");
}

function toast(msg, erro) {
  const el = $("toast");
  el.textContent = msg;
  el.className = erro ? "erro" : "";
  el.hidden = false;
  clearTimeout(toast._t);
  toast._t = setTimeout(() => { el.hidden = true; }, 3500);
}

async function comando(corpo) {
  const cab = { "Content-Type": "application/json" };
  if (token) cab["X-Token"] = token;
  let r;
  try {
    r = await fetch("/api/comando", { method: "POST", headers: cab, body: JSON.stringify(corpo) });
  } catch (e) { toast("Sem comunicação com a Raspberry Pi", true); return; }
  const j = await r.json().catch(() => ({}));
  if (r.status === 401) {
    const t = prompt("Token de acesso da HMI:");
    if (t) { token = t; try { localStorage.setItem("forno_token", t); } catch (e) { } return comando(corpo); }
    return;
  }
  if (j.ok) toast(corpo.comando + ": ok");
  else toast(corpo.comando + ": " + (j.descricao || j.detalhe || j.erro || "erro"), true);
  atualizar();
}

function badge(id, on) { const b = $(id); b.classList.toggle("on", !!on); b.classList.toggle("off", !on); }

function render(e) {
  const t = e.telemetria || {};
  badge("b-porta", e.porta_aberta);
  badge("b-esp", e.esp32_online);
  badge("b-link", e.esp32_online && t.link === 1);
  $("temp").textContent = t.temp_atual !== undefined ? Number(t.temp_atual).toFixed(1) : "--.-";
  $("sp").textContent = t.setpoint ? Number(t.setpoint).toFixed(0) : "---";
  const est = t.estado || "—";
  $("estado").textContent = e.esp32_online ? est : "ESP32 OFFLINE";
  $("estado").className = "estado-tag " + (e.esp32_online ? est : "FALHA");
  $("restante").textContent = mmss(t.tempo_restante_s);
  $("total").textContent = mmss(t.tempo_total_s);
  const tot = t.tempo_total_s || 0;
  $("progresso").style.width = tot ? (100 * (tot - t.tempo_restante_s) / tot).toFixed(1) + "%" : "0";
  $("heater").classList.toggle("on", t.status_heater === 1);
  $("pot").textContent = Number(t.potencia ?? 0).toFixed(0);
  $("fan").textContent = t.fan_speed ?? 0;
  $("cesto").textContent = t.cesto === undefined ? "—" : (t.cesto ? "fechado" : "ABERTO");
  $("modo").textContent = t.modo || "—";
  const f = $("falha");
  f.hidden = est !== "FALHA";
  f.textContent = "Falha: " + (t.falha || "") + " — corrija a causa e use “Reset falha”.";
  $("eventos").innerHTML = (e.eventos || []).slice().reverse()
    .map(([h, txt]) => `<li><time>${h}</time>${txt.replace(/</g, "&lt;")}</li>`).join("");
  $("sessao").textContent = e.sessao_log ? "(gravando " + e.sessao_log + ")" : "";
  for (const p of e.historico || []) { hist.push(p); ultimoT = Math.max(ultimoT, p.t); }
  const limite = e.agora - 3600;
  while (hist.length && hist[0].t < limite) hist.shift();
  desenhar(e.agora);
}

function desenhar(agora) {
  const cv = $("cv"), g = cv.getContext("2d");
  const W = cv.width, H = cv.height, m = { l: 44, r: 40, t: 10, b: 24 };
  const janela = Number($("janela").value);
  const pts = hist.filter((p) => p.t >= agora - janela);
  g.clearRect(0, 0, W, H);
  const tmax = Math.max(60, ...pts.map((p) => Math.max(p.temp, p.sp))) * 1.08;
  const x = (t) => m.l + (W - m.l - m.r) * (1 - (agora - t) / janela);
  const y = (v) => H - m.b - (H - m.t - m.b) * (v / tmax);
  const yp = (v) => H - m.b - (H - m.t - m.b) * (v / 100);
  g.font = "12px system-ui"; g.fillStyle = "#6b6f76"; g.strokeStyle = "#eee"; g.lineWidth = 1;
  for (let v = 0; v <= tmax; v += tmax > 120 ? 50 : 20) {
    g.beginPath(); g.moveTo(m.l, y(v)); g.lineTo(W - m.r, y(v)); g.stroke();
    g.fillText(v + "°", 6, y(v) + 4);
  }
  for (let k = 0; k <= 5; k++) {
    const t = agora - janela + (janela * k) / 5;
    g.fillText("-" + Math.round((agora - t) / 60) + " min", x(t) - 18, H - 6);
  }
  g.fillText("100%", W - m.r + 4, yp(100) + 4);
  // potência (área)
  g.fillStyle = "rgba(194,65,12,.18)";
  for (let i = 1; i < pts.length; i++) {
    const a = pts[i - 1], b = pts[i];
    if (b.t - a.t > 5) continue;
    g.fillRect(x(a.t), yp(a.pot), Math.max(1, x(b.t) - x(a.t)), yp(0) - yp(a.pot));
  }
  const linha = (campo, cor, tracejado) => {
    g.strokeStyle = cor; g.lineWidth = 2; g.setLineDash(tracejado ? [6, 4] : []);
    g.beginPath();
    let ini = true;
    for (let i = 0; i < pts.length; i++) {
      const p = pts[i];
      if (campo === "sp" && !p.sp) { ini = true; continue; }
      if (i > 0 && p.t - pts[i - 1].t > 5) ini = true;
      ini ? g.moveTo(x(p.t), y(p[campo])) : g.lineTo(x(p.t), y(p[campo]));
      ini = false;
    }
    g.stroke(); g.setLineDash([]);
  };
  linha("sp", "#1d4ed8", true);
  linha("temp", "#c2410c", false);
}

async function atualizar() {
  try {
    const r = await fetch("/api/estado?desde=" + ultimoT);
    render(await r.json());
  } catch (e) {
    badge("b-porta", false); badge("b-esp", false); badge("b-link", false);
  }
}

async function atualizarLogs() {
  try {
    const l = await (await fetch("/api/logs")).json();
    $("logs").innerHTML = l.slice(0, 20).map((a) =>
      `<li><a href="/api/logs/${a.nome}">${a.nome}</a> <small>${(a.bytes / 1024).toFixed(1)} kB</small></li>`).join("")
      || "<li><small>nenhum log ainda</small></li>";
  } catch (e) { /* tenta de novo depois */ }
}

document.querySelectorAll(".presets button").forEach((b) => b.addEventListener("click", () => {
  $("in-temp").value = b.dataset.t; $("in-tempo").value = b.dataset.m;
}));
const val = (id) => $(id).value;
$("bt-start").onclick = () => comando({ comando: "START", temp_target: Number(val("in-temp")), tempo_min: Number(val("in-tempo")) });
$("bt-set").onclick = () => comando({ comando: "SET", temp_target: Number(val("in-temp")), tempo_min: Number(val("in-tempo")) });
$("bt-pause").onclick = () => comando({ comando: "PAUSE" });
$("bt-resume").onclick = () => comando({ comando: "RESUME" });
$("bt-stop").onclick = () => comando({ comando: "STOP" });
$("bt-reset").onclick = () => comando({ comando: "RESET" });
$("bt-config").onclick = () => {
  const c = { comando: "CONFIG", modo: val("in-modo") };
  for (const [k, id] of [["kp", "in-kp"], ["ki", "in-ki"], ["kd", "in-kd"], ["histerese", "in-hist"], ["ventoinha", "in-vent"]]) {
    if (val(id) !== "") c[k] = Number(val(id));
  }
  comando(c);
};
$("janela").onchange = () => desenhar(Date.now() / 1000);

atualizar(); atualizarLogs();
setInterval(atualizar, 1000);
setInterval(atualizarLogs, 10000);
