import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';
import { EffectComposer } from 'three/addons/postprocessing/EffectComposer.js';
import { RenderPass } from 'three/addons/postprocessing/RenderPass.js';
import { UnrealBloomPass } from 'three/addons/postprocessing/UnrealBloomPass.js';

const TREE_SVC_UUID = '7a3e0001-5452-4545-3031-000000000000';
const TREE_CHAR_SCHEDULE = '7a3e0003-5452-4545-3031-000000000000';
const TREE_CHAR_APPEARANCE = '7a3e0004-5452-4545-3031-000000000000';
const TREE_CHAR_TLV = '7a3e0005-5452-4545-3031-000000000000';
const TREE_CHAR_CMD = '7a3e0006-5452-4545-3031-000000000000';

const hostEl = document.getElementById('canvas-host');
const scene = new THREE.Scene();
scene.background = new THREE.Color(0x070b11);

const camera = new THREE.PerspectiveCamera(
  38,
  hostEl.clientWidth / Math.max(1, hostEl.clientHeight),
  0.005,
  2.0,
);
camera.position.set(0.095, 0.025, 0.165);

const renderer = new THREE.WebGLRenderer({ antialias: true });
renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
renderer.setSize(hostEl.clientWidth, hostEl.clientHeight);
renderer.toneMapping = THREE.ACESFilmicToneMapping;
renderer.toneMappingExposure = 1.15;
hostEl.appendChild(renderer.domElement);

const controls = new OrbitControls(camera, renderer.domElement);
controls.enableDamping = true;
controls.dampingFactor = 0.07;
controls.target.set(0, 0, 0);

const composer = new EffectComposer(renderer);
composer.addPass(new RenderPass(scene, camera));
const bloomPass = new UnrealBloomPass(
  new THREE.Vector2(hostEl.clientWidth, hostEl.clientHeight),
  0.65,
  0.45,
  0.35,
);
composer.addPass(bloomPass);

// Studio lighting
scene.add(new THREE.AmbientLight(0xdbe8ff, 0.8));
const keyLight = new THREE.DirectionalLight(0xfff4e0, 2.2);
keyLight.position.set(0.18, 0.25, 0.25);
scene.add(keyLight);
const rimLight = new THREE.DirectionalLight(0x8bb8ff, 1.3);
rimLight.position.set(-0.2, 0.12, -0.22);
scene.add(rimLight);
const fillLight = new THREE.DirectionalLight(0xffeed6, 0.7);
fillLight.position.set(0.0, -0.15, 0.18);
scene.add(fillLight);

// Stack frame matching render/build_scene.py:
// GLB coords (m): X in [0..0.070], Y = stack [0..0.014], Z in [0..0.105] (tip at Z=0)
// Rotate +90 deg around X so tip is +Y up and front Board B faces +Z.
const stackFrame = new THREE.Group();
stackFrame.rotation.x = Math.PI / 2;
scene.add(stackFrame);

const boardOrigin = new THREE.Group();
boardOrigin.position.set(-0.035, -0.007, -0.0525);
stackFrame.add(boardOrigin);

function makeGlowTexture() {
  const c = document.createElement('canvas');
  c.width = 64;
  c.height = 64;
  const ctx = c.getContext('2d');
  const g = ctx.createRadialGradient(32, 32, 2, 32, 32, 32);
  g.addColorStop(0.0, 'rgba(255,255,255,1.0)');
  g.addColorStop(0.28, 'rgba(255,255,255,0.65)');
  g.addColorStop(0.65, 'rgba(255,255,255,0.16)');
  g.addColorStop(1.0, 'rgba(255,255,255,0.0)');
  ctx.fillStyle = g;
  ctx.fillRect(0, 0, 64, 64);
  const tex = new THREE.CanvasTexture(c);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

const glowTex = makeGlowTexture();
const ledVisuals = [];
let autoOrbit = false;
let bleServer = null;
let bleChars = {};

function buildFallbackBoard(geom, yBase, thickM) {
  const pts = geom.outline_mm;
  const shape = new THREE.Shape();
  // Shape in XY, extruded along Z, then rotated into XZ plane
  pts.forEach(([x, y], idx) => {
    const sx = x * 0.001;
    const sy = -y * 0.001;
    if (idx === 0) shape.moveTo(sx, sy);
    else shape.lineTo(sx, sy);
  });
  shape.closePath();
  const geo = new THREE.ExtrudeGeometry(shape, { depth: thickM, bevelEnabled: false });
  const mat = new THREE.MeshStandardMaterial({
    color: 0x12151b,
    roughness: 0.45,
    metalness: 0.15,
  });
  const mesh = new THREE.Mesh(geo, mat);
  mesh.rotation.x = -Math.PI / 2;
  mesh.position.y = yBase;
  return mesh;
}

function addStandoffsAndLEDs(geom) {
  const brassMat = new THREE.MeshStandardMaterial({
    color: 0xd9a84e,
    roughness: 0.25,
    metalness: 0.9,
  });
  for (const [hx, hy] of geom.mount_holes_mm) {
    const cyl = new THREE.Mesh(new THREE.CylinderGeometry(0.0022, 0.0022, 0.012, 6), brassMat);
    cyl.position.set(hx * 0.001, 0.007, hy * 0.001);
    boardOrigin.add(cyl);
  }

  const ledGeo = new THREE.BoxGeometry(0.0011, 0.0005, 0.0011);
  for (let i = 0; i < 16; i++) {
    const item = geom.leds.find((l) => l.ref === `D${i + 1}`);
    const isFront = item.board === 'B';
    const x = item.x_mm * 0.001;
    const z = item.y_mm * 0.001;
    const y = isFront ? 0.01435 : -0.00035;

    const mat = new THREE.MeshStandardMaterial({
      color: 0x181c22,
      emissive: new THREE.Color(0x000000),
      emissiveIntensity: 3.5,
      roughness: 0.25,
    });
    const die = new THREE.Mesh(ledGeo, mat);
    die.position.set(x, y, z);
    boardOrigin.add(die);

    const spriteMat = new THREE.SpriteMaterial({
      map: glowTex,
      color: 0x000000,
      transparent: true,
      opacity: 0.0,
      blending: THREE.AdditiveBlending,
      depthWrite: false,
    });
    const sprite = new THREE.Sprite(spriteMat);
    sprite.position.set(x, y + (isFront ? 0.0012 : -0.0012), z);
    sprite.scale.set(0.016, 0.016, 1);
    boardOrigin.add(sprite);

    ledVisuals[i] = { mat, spriteMat };
  }
}

async function initScene() {
  const geom = await (await fetch('/api/geometry')).json();
  addStandoffsAndLEDs(geom);

  const loader = new GLTFLoader();
  const loadBoard = (url, yOffset) =>
    new Promise((resolve) => {
      loader.load(
        url,
        (gltf) => {
          gltf.scene.position.y = yOffset;
          boardOrigin.add(gltf.scene);
          resolve(true);
        },
        undefined,
        () => resolve(false),
      );
    });

  const okA = await loadBoard('/assets/tree-a.glb', 0.0);
  const okB = await loadBoard('/assets/tree-b.glb', 0.013);
  if (!okA) boardOrigin.add(buildFallbackBoard(geom, 0.0, 0.001));
  if (!okB) boardOrigin.add(buildFallbackBoard(geom, 0.013, 0.001));
}

initScene();

function setCameraPreset(name) {
  document.querySelectorAll('.camera-bar [data-cam]').forEach((b) => {
    b.classList.toggle('active', b.dataset.cam === name);
  });
  const dist = 0.19;
  if (name === 'front') camera.position.set(0, 0, dist);
  else if (name === 'back') camera.position.set(0, 0, -dist);
  else if (name === 'side') camera.position.set(dist, 0.01, 0.01);
  else camera.position.set(0.095, 0.025, 0.165);
  controls.target.set(0, 0, 0);
  controls.update();
}

document.querySelectorAll('.camera-bar [data-cam]').forEach((btn) => {
  btn.addEventListener('click', () => setCameraPreset(btn.dataset.cam));
});

const orbitBtn = document.getElementById('btn-orbit');
orbitBtn.addEventListener('click', () => {
  autoOrbit = !autoOrbit;
  controls.autoRotate = autoOrbit;
  controls.autoRotateSpeed = 1.8;
  orbitBtn.classList.toggle('active', autoOrbit);
});

window.addEventListener('resize', () => {
  const w = hostEl.clientWidth;
  const h = Math.max(1, hostEl.clientHeight);
  camera.aspect = w / h;
  camera.updateProjectionMatrix();
  renderer.setSize(w, h);
  composer.setSize(w, h);
});

function animate() {
  requestAnimationFrame(animate);
  controls.update();
  composer.render();
}
animate();

// --- Command & SSE wiring ---
async function sendSim(cmd) {
  try {
    await fetch('/cmd', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ cmd }),
    });
  } catch (err) {
    console.warn('sendSim failed:', err);
  }
}

function rgbToHex([r, g, b]) {
  return (
    '#' +
    [r, g, b]
      .map((v) => Math.max(0, Math.min(255, v)).toString(16).padStart(2, '0'))
      .join('')
  );
}

function formatHMS(sec) {
  const h = Math.floor(sec / 3600) % 24;
  const m = Math.floor((sec % 3600) / 60);
  const s = sec % 60;
  return `${String(h).padStart(2, '0')}:${String(m).padStart(2, '0')}:${String(s).padStart(2, '0')}`;
}

function minToTimeStr(min) {
  const m = min >= 1440 ? 0 : min;
  return `${String(Math.floor(m / 60)).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}`;
}

function timeStrToMin(str, isEnd) {
  const [hh, mm] = str.split(':').map((x) => parseInt(x, 10) || 0);
  const total = hh * 60 + mm;
  return isEnd && total === 0 ? 1440 : total;
}

const elDot = document.getElementById('conn-dot');
const elMode = document.getElementById('val-mode');
const elTime = document.getElementById('val-time');
const elRail = document.getElementById('val-rail');
const elLedUa = document.getElementById('val-led-ua');
const elCellUa = document.getElementById('val-cell-ua');
const elBleAdv = document.getElementById('val-ble-adv');
const elAutonomy = document.getElementById('val-autonomy');

let userDragging = false;
let syncedControlsOnce = false;
let currentFlags = 1;

function updateUI(d) {
  elDot.classList.add('online');
  currentFlags = d.flg & 0xff;
  elMode.textContent = d.mode;
  elMode.className = `value badge ${d.mode}`;
  elTime.textContent = formatHMS(d.lsec);
  elRail.textContent = d.tps ? '3.5 V (LIT)' : '3.0 V (IDLE)';
  elLedUa.textContent = `${d.rail} / ${d.cap} µA`;
  elCellUa.textContent = `${d.cell} / ${d.sleep} µA`;
  elBleAdv.textContent = d.adv === 0 ? 'OFF (SW1)' : `${d.adv} ms${d.pair ? ' (PAIR)' : ''}`;
  elAutonomy.textContent = `${(d.d10 / 10).toFixed(1)} d`;
  document.getElementById('lbl-scale').textContent = `(${d.scale}%)`;

  if (d.leds && ledVisuals.length === 16) {
    for (let i = 0; i < 16; i++) {
      const [r, g, b] = d.leds[i];
      const v = ledVisuals[i];
      const maxC = Math.max(r, g, b) / 255.0;
      v.mat.emissive.setRGB(r / 255.0, g / 255.0, b / 255.0);
      v.spriteMat.color.setRGB(r / 255.0, g / 255.0, b / 255.0);
      v.spriteMat.opacity = maxC > 0 ? Math.min(0.95, 0.25 + maxC * 0.7) : 0.0;
    }
  }

  if (!userDragging) {
    document.getElementById('inp-effect').value = String(d.eff);
    document.getElementById('inp-vbat').value = String(d.vbat);
    document.getElementById('lbl-vbat').textContent = `${(d.vbat / 1000).toFixed(2)} V`;
    const mins = Math.floor(d.lsec / 60);
    document.getElementById('inp-time').value = String(mins);
    document.getElementById('lbl-scrub').textContent = minToTimeStr(mins);
    document.getElementById('inp-cap').value = String(d.cap);
    document.getElementById('lbl-cap').textContent = `${d.cap} µA`;
    document.getElementById('inp-speed').value = String(d.spd);
    document.getElementById('lbl-speed').textContent = String(d.spd);
    document.getElementById('inp-twinkle').value = String(d.twk);
    document.getElementById('lbl-twinkle').textContent = String(d.twk);
  }

  if (!syncedControlsOnce) {
    syncedControlsOnce = true;
    document.getElementById('inp-star').value = rgbToHex(d.star);
    document.getElementById('inp-pri').value = rgbToHex(d.pri);
    document.getElementById('inp-sec').value = rgbToHex(d.sec);
    document.getElementById('inp-sym').checked = (d.flg & 1) !== 0;
    document.getElementById('inp-sleep-adv').value = String(d.sleep_adv);
    if (d.win && d.win.length >= 2) {
      document.getElementById('win0-s').value = minToTimeStr(d.win[0][0]);
      document.getElementById('win0-e').value = minToTimeStr(d.win[0][1]);
      document.getElementById('win1-s').value = minToTimeStr(d.win[1][0]);
      document.getElementById('win1-e').value = minToTimeStr(d.win[1][1]);
    }
  }
}

const es = new EventSource('/events');
es.onmessage = (ev) => {
  try {
    updateUI(JSON.parse(ev.data));
  } catch (_) {}
};
es.onerror = () => elDot.classList.remove('online');

document.querySelectorAll('input[type="range"]').forEach((el) => {
  el.addEventListener('pointerdown', () => { userDragging = true; });
  el.addEventListener('pointerup', () => { setTimeout(() => { userDragging = false; }, 250); });
});

document.getElementById('btn-sw1-short').addEventListener('click', () => sendSim('sim btn short'));
document.getElementById('btn-sw1-long').addEventListener('click', () => sendSim('sim btn long'));

document.getElementById('inp-vbat').addEventListener('input', (e) => {
  const mv = e.target.value;
  document.getElementById('lbl-vbat').textContent = `${(mv / 1000).toFixed(2)} V`;
  sendSim(`sim vbat ${mv}`);
});

document.getElementById('inp-time').addEventListener('input', (e) => {
  const mins = parseInt(e.target.value, 10);
  document.getElementById('lbl-scrub').textContent = minToTimeStr(mins);
  const now = new Date();
  now.setHours(Math.floor(mins / 60), mins % 60, 0, 0);
  const tzMin = -now.getTimezoneOffset();
  const epoch = Math.floor(now.getTime() / 1000);
  sendSim(`sim time ${epoch} ${tzMin}`);
});

document.querySelectorAll('#timescale-seg button').forEach((btn) => {
  btn.addEventListener('click', () => {
    document.querySelectorAll('#timescale-seg button').forEach((b) => b.classList.remove('active'));
    btn.classList.add('active');
    sendSim(`sim timescale ${btn.dataset.ts}`);
  });
});

document.getElementById('btn-sync-host').addEventListener('click', () => {
  const now = new Date();
  sendSim(`sim time ${Math.floor(now.getTime() / 1000)} ${-now.getTimezoneOffset()}`);
});

async function pushAppearanceToBLE() {
  if (!bleChars.appearance) return;
  const eff = parseInt(document.getElementById('inp-effect').value, 10);
  const spd = parseInt(document.getElementById('inp-speed').value, 10);
  const twk = parseInt(document.getElementById('inp-twinkle').value, 10);
  const nextFlags = document.getElementById('inp-sym').checked
    ? (currentFlags | 0x01)
    : (currentFlags & ~0x01);
  const cap = parseInt(document.getElementById('inp-cap').value, 10);
  const hex2rgb = (id) => {
    const h = document.getElementById(id).value.slice(1);
    return [parseInt(h.slice(0, 2), 16), parseInt(h.slice(2, 4), 16), parseInt(h.slice(4, 6), 16)];
  };
  const buf = new Uint8Array(16);
  const dv = new DataView(buf.buffer);
  buf[0] = eff; buf[1] = spd; buf[2] = twk; buf[3] = nextFlags;
  dv.setUint16(4, cap, true);
  buf.set(hex2rgb('inp-star'), 6);
  buf.set(hex2rgb('inp-pri'), 9);
  buf.set(hex2rgb('inp-sec'), 12);
  try {
    await bleChars.appearance.writeValue(buf);
  } catch (err) {
    console.warn('BLE appearance write failed:', err);
  }
}

document.getElementById('inp-effect').addEventListener('change', (e) => {
  sendSim(`sim effect ${e.target.value}`);
  pushAppearanceToBLE();
});

document.getElementById('inp-cap').addEventListener('input', (e) => {
  document.getElementById('lbl-cap').textContent = `${e.target.value} µA`;
  sendSim(`sim cap ${e.target.value}`);
  pushAppearanceToBLE();
});

document.getElementById('inp-speed').addEventListener('input', (e) => {
  document.getElementById('lbl-speed').textContent = e.target.value;
  sendSim(`sim speed ${e.target.value}`);
  pushAppearanceToBLE();
});

document.getElementById('inp-twinkle').addEventListener('input', (e) => {
  document.getElementById('lbl-twinkle').textContent = e.target.value;
  sendSim(`sim twinkle ${e.target.value}`);
  pushAppearanceToBLE();
});

document.getElementById('inp-sym').addEventListener('change', (e) => {
  currentFlags = e.target.checked ? (currentFlags | 0x01) : (currentFlags & ~0x01);
  sendSim(`sim flags ${currentFlags.toString(16).padStart(2, '0')}`);
  pushAppearanceToBLE();
});

for (const [id, tag] of [['inp-star', 'star'], ['inp-pri', 'pri'], ['inp-sec', 'sec']]) {
  document.getElementById(id).addEventListener('input', (e) => {
    sendSim(`sim color ${tag} ${e.target.value.slice(1)}`);
    pushAppearanceToBLE();
  });
}

document.getElementById('inp-sleep-adv').addEventListener('change', async (e) => {
  const ms = parseInt(e.target.value, 10);
  sendSim(`sim adv ${ms}`);
  if (bleChars.tlv) {
    const buf = new Uint8Array([0x01, 0x02, ms & 0xff, (ms >> 8) & 0xff]);
    await bleChars.tlv.writeValue(buf);
  }
});

document.getElementById('btn-apply-win').addEventListener('click', () => {
  const w0s = timeStrToMin(document.getElementById('win0-s').value, false);
  const w0e = timeStrToMin(document.getElementById('win0-e').value, true);
  const w1s = timeStrToMin(document.getElementById('win1-s').value, false);
  const w1e = timeStrToMin(document.getElementById('win1-e').value, true);
  sendSim(`sim window 0 ${w0s} ${w0e}`);
  sendSim(`sim window 1 ${w1s} ${w1e}`);
});

document.querySelectorAll('[data-cmd]').forEach((btn) => {
  btn.addEventListener('click', async () => {
    const id = parseInt(btn.dataset.cmd, 10);
    sendSim(`sim cmd ${id}`);
    if (bleChars.cmd) {
      await bleChars.cmd.writeValue(new Uint8Array([id]));
    }
  });
});

document.getElementById('btn-webble').addEventListener('click', async () => {
  if (!navigator.bluetooth) {
    alert('Web Bluetooth is not supported in this browser (use Chrome/Edge on HTTPS or localhost).');
    return;
  }
  try {
    const dev = await navigator.bluetooth.requestDevice({
      filters: [{ services: [TREE_SVC_UUID] }],
    });
    bleServer = await dev.gatt.connect();
    const svc = await bleServer.getPrimaryService(TREE_SVC_UUID);
    bleChars = {
      schedule: await svc.getCharacteristic(TREE_CHAR_SCHEDULE),
      appearance: await svc.getCharacteristic(TREE_CHAR_APPEARANCE),
      tlv: await svc.getCharacteristic(TREE_CHAR_TLV),
      cmd: await svc.getCharacteristic(TREE_CHAR_CMD),
    };
    document.getElementById('btn-webble').textContent = 'BLE Connected';
  } catch (err) {
    console.warn('Web BLE cancelled or failed:', err);
  }
});
