// ========================================================
// 3D planet viewer for the Panategwa d map page
// ========================================================
// The planet is built here in JavaScript with three.js: a sphere with the
// flat map image wrapped around it. No model file is needed. To change the
// planet, just replace the map image.
//
// The nation (ethnotype) links on the 2D map are reused for the 3D view.
// Their positions (left / top percentages from the page CSS) are turned into
// points on the sphere, and each frame those points are projected back onto
// the screen. So the names sit on their map places and move with the planet.
// A name hides when its place turns to the far side.
//
// Drag rotates the planet, the mouse wheel zooms. The map image is also used
// as a bump map, so darker areas on the map look lower and brighter areas
// look higher.
//
// The router re-imports this module on every visit and calls the dispose
// function registered on window.PanategwaRouteDispose, so the WebGL renderer
// and its loop are cleaned up when you leave the page.
import * as THREE from "../../../vendor/three/three.module.js";

var MAP_URL = "../../../images/panategwa-d-map.jpg";

// The planet is a sphere of this diameter, in scene units.
var MODEL_SIZE = 4;
var SPIN_SPEED = 0.12;
// Closest zoom keeps the whole sphere in view (camera FOV is 40 degrees).
var ZOOM_MIN = 5.8;
var ZOOM_MAX = 12;

var stage = null;
var container = null;
var note = null;
var renderer = null;
var scene = null;
var camera = null;
var planetGroup = null;
var sphereMesh = null;
var labelItems = [];
var frameId = 0;
var lastTime = 0;
var dragging = false;
var lastX = 0;
var lastY = 0;
var resizeObserver = null;
var listeners = null;
var starField = null;
var showButton = null;
var mapButtons = [];
var active = false;
var started = false;

// Scratch objects, so the animation loop does not make new ones each frame.
var tmpCenter = new THREE.Vector3();
var tmpWorld = new THREE.Vector3();
var tmpNormal = new THREE.Vector3();
var tmpToCamera = new THREE.Vector3();
var tmpProjected = new THREE.Vector3();

function setNote(text) {
  if (!note) return;
  note.textContent = text;
  note.hidden = !text;
}

function prefersNoMotion() {
  if (document.documentElement.getAttribute("data-anim") === "none") return true;
  return window.matchMedia("(prefers-reduced-motion: reduce)").matches;
}

function bind() {
  if (started) return;
  started = true;

  stage = document.getElementById("planet-3d");
  if (!stage) return;

  container = stage.closest(".container");
  note = document.getElementById("planet-3d-note");

  showButton = document.getElementById("show-3d-button");
  if (showButton) showButton.addEventListener("click", show3D);

  // The flat "Map" button calls window.showMap(). This listener closes the
  // 3D view again.
  mapButtons = Array.prototype.slice.call(
    document.querySelectorAll('button[onclick^="showMap("]')
  );
  mapButtons.forEach(function (button) {
    button.addEventListener("click", hide3D);
  });
  setActiveButton(null);

  collectLabels();
}

// Reads each nation link's place on the flat map from its CSS (left / top
// percentages of the .container box) and keeps it as a fraction 0..1.
// Marks the button of the view that is showing.
function setActiveButton(active) {
  if (showButton) showButton.classList.toggle("is-active", active === showButton);
  mapButtons.forEach(function (button) {
    button.classList.toggle("is-active", active === button);
  });
}

function collectLabels() {
  labelItems = [];
  if (!container) return;

  var width = container.clientWidth || 900;
  var height = container.clientHeight || 675;

  container.querySelectorAll(".ethnotype").forEach(function (link) {
    var style = window.getComputedStyle(link);
    var left = parseFloat(style.left);
    var top = parseFloat(style.top);
    if (!isFinite(left) || !isFinite(top)) return;

    labelItems.push({
      el: link,
      u: left / width,
      v: top / height,
      anchor: null
    });
  });
}

function initScene() {
  renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true });
  renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
  renderer.outputColorSpace = THREE.SRGBColorSpace;
  stage.insertBefore(renderer.domElement, note);

  scene = new THREE.Scene();
  camera = new THREE.PerspectiveCamera(40, 1, 0.1, 100);
  camera.position.set(0, 0, 6.5);

  scene.add(new THREE.HemisphereLight(0xffffff, 0x1e293b, 1.3));
  var sun = new THREE.DirectionalLight(0xffffff, 2.2);
  sun.position.set(5, 3, 6);
  scene.add(sun);

  planetGroup = new THREE.Group();
  scene.add(planetGroup);

  listeners = new AbortController();
  var canvas = renderer.domElement;
  canvas.addEventListener("pointerdown", onPointerDown, { signal: listeners.signal });
  window.addEventListener("pointermove", onPointerMove, { signal: listeners.signal });
  window.addEventListener("pointerup", onPointerUp, { signal: listeners.signal });
  canvas.addEventListener("wheel", onWheel, { signal: listeners.signal, passive: false });

  if (window.ResizeObserver) {
    resizeObserver = new ResizeObserver(resize);
    resizeObserver.observe(stage);
  } else {
    window.addEventListener("resize", resize, { signal: listeners.signal });
  }

  buildPlanet();
  resize();
}

function buildPlanet() {
  setNote("Loading the map...");
  var textureLoader = new THREE.TextureLoader();
  textureLoader.load(
    MAP_URL,
    onMapTexture,
    undefined,
    function () {
      setNote("Could not load the map image.");
    }
  );
}

function onMapTexture(texture) {
  texture.colorSpace = THREE.SRGBColorSpace;
  texture.anisotropy = renderer.capabilities.getMaxAnisotropy();

  var material = new THREE.MeshStandardMaterial({
    map: texture,
    bumpMap: texture,
    bumpScale: 0.06,
    roughness: 0.95,
    metalness: 0
  });
  var radius = MODEL_SIZE / 2;
  sphereMesh = new THREE.Mesh(
    new THREE.SphereGeometry(radius, 64, 48),
    material
  );
  sphereMesh.rotation.y = -Math.PI / 2;
  planetGroup.add(sphereMesh);

  // A few faint stars far behind the planet, so space does not look empty.
  addStars();

  // A thin glowing shell just above the surface, like an atmosphere.
  var glow = new THREE.Mesh(
    new THREE.SphereGeometry(radius * 1.03, 48, 32),
    new THREE.MeshBasicMaterial({
      color: 0x6fb7ff,
      transparent: true,
      opacity: 0.12,
      side: THREE.BackSide,
      depthWrite: false
    })
  );
  planetGroup.add(glow);

  addLabelAnchors(radius);
  setNote("3D planet: " + MAP_URL.split("/").pop());
}

function addStars() {
  var count = 700;
  var positions = new Float32Array(count * 3);
  for (var i = 0; i < count; i++) {
    var z = Math.random() * 2 - 1;
    var angle = Math.random() * Math.PI * 2;
    var radius = 26 + Math.random() * 10;
    var spread = Math.sqrt(1 - z * z);
    positions[i * 3] = Math.cos(angle) * spread * radius;
    positions[i * 3 + 1] = z * radius;
    positions[i * 3 + 2] = Math.sin(angle) * spread * radius;
  }
  var geometry = new THREE.BufferGeometry();
  geometry.setAttribute("position", new THREE.BufferAttribute(positions, 3));
  starField = new THREE.Points(
    geometry,
    new THREE.PointsMaterial({
      color: 0xdbeafe,
      size: 0.16,
      sizeAttenuation: true,
      transparent: true,
      opacity: 0.85,
      depthWrite: false
    })
  );
  scene.add(starField);
}

// Same mapping as THREE.SphereGeometry: u = image left to right (0..1),
// v = image top to bottom (0..1). A point at (u, v) on the flat map is put
// at the same place on the sphere, as a child of the sphere mesh, so it
// turns with the planet.
function addLabelAnchors(radius) {
  labelItems.forEach(function (item) {
    var phi = item.u * Math.PI * 2;
    var theta = item.v * Math.PI;
    var sinTheta = Math.sin(theta);
    var anchor = new THREE.Object3D();
    anchor.position.set(
      -radius * Math.cos(phi) * sinTheta,
      radius * Math.cos(theta),
      radius * Math.sin(phi) * sinTheta
    );
    sphereMesh.add(anchor);
    item.anchor = anchor;
  });
}

// Moves each nation link to where its anchor point is on screen now.
function updateLabels() {
  if (!container || !camera || !sphereMesh || !labelItems.length) return;

  var stageRect = stage.getBoundingClientRect();
  var containerRect = container.getBoundingClientRect();
  var originX = stageRect.left - containerRect.left;
  var originY = stageRect.top - containerRect.top;
  var width = stageRect.width;
  var height = stageRect.height;
  if (!width || !height) return;

  sphereMesh.getWorldPosition(tmpCenter);
  tmpToCamera.subVectors(camera.position, tmpCenter).normalize();

  labelItems.forEach(function (item) {
    if (!item.anchor) return;
    item.anchor.getWorldPosition(tmpWorld);

    // Hide the name when its place is on the far side of the planet.
    tmpNormal.subVectors(tmpWorld, tmpCenter).normalize();
    var facing = tmpNormal.dot(tmpToCamera);
    if (facing < 0.15) {
      item.el.style.visibility = "hidden";
      return;
    }

    tmpProjected.copy(tmpWorld).project(camera);
    var x = originX + (tmpProjected.x * 0.5 + 0.5) * width;
    var y = originY + (-tmpProjected.y * 0.5 + 0.5) * height;

    item.el.style.visibility = "visible";
    item.el.style.left = x + "px";
    item.el.style.top = y + "px";
    // Keep the label's own corner on its point, like on the flat map, so
    // the name does not sit too far to the left.
    item.el.style.transform = "none";
    // Near the edge of the globe the name fades a little.
    item.el.style.opacity = Math.min(1, 0.35 + (facing - 0.15) * 3).toFixed(2);
  });
}

function resetLabels() {
  labelItems.forEach(function (item) {
    item.el.style.left = "";
    item.el.style.top = "";
    item.el.style.transform = "";
    item.el.style.visibility = "";
    item.el.style.opacity = "";
  });
}

function show3D() {
  if (!stage) return;
  if (!renderer) initScene();

  container.classList.add("mode-3d");
  stage.hidden = false;
  active = true;
  setActiveButton(showButton);
  resize();

  lastTime = performance.now();
  if (!frameId) frameId = requestAnimationFrame(tick);
}

function hide3D() {
  if (!stage) return;
  active = false;
  dragging = false;
  if (container) container.classList.remove("mode-3d");
  stage.hidden = true;
  resetLabels();
  setActiveButton(mapButtons[0] || null);
  if (frameId) {
    cancelAnimationFrame(frameId);
    frameId = 0;
  }
}

function tick(now) {
  frameId = requestAnimationFrame(tick);
  var dt = Math.min((now - lastTime) / 1000, 0.1);
  lastTime = now;

  if (!active || !renderer || !scene || !camera) return;

  if (!dragging && !prefersNoMotion()) {
    planetGroup.rotation.y += dt * SPIN_SPEED;
  }
  camera.updateMatrixWorld();
  updateLabels();
  renderer.render(scene, camera);
}

function onPointerDown(event) {
  if (!active || event.button !== 0) return;
  dragging = true;
  lastX = event.clientX;
  lastY = event.clientY;
  if (renderer.domElement.setPointerCapture) {
    renderer.domElement.setPointerCapture(event.pointerId);
  }
}

function onPointerMove(event) {
  if (!dragging || !active || !planetGroup) return;
  var dx = event.clientX - lastX;
  var dy = event.clientY - lastY;
  lastX = event.clientX;
  lastY = event.clientY;

  planetGroup.rotation.y += dx * 0.006;
  planetGroup.rotation.x = Math.max(
    -1.2,
    Math.min(1.2, planetGroup.rotation.x + dy * 0.004)
  );
}

function onPointerUp() {
  dragging = false;
}

function onWheel(event) {
  if (!active || !camera) return;
  event.preventDefault();
  camera.position.z = Math.max(
    ZOOM_MIN,
    Math.min(ZOOM_MAX, camera.position.z + event.deltaY * 0.002)
  );
}

function resize() {
  if (!renderer || !stage) return;
  var width = stage.clientWidth || 900;
  var height = stage.clientHeight || 675;
  renderer.setSize(width, height, false);
  if (camera) {
    camera.aspect = width / height;
    camera.updateProjectionMatrix();
  }
}

function dispose() {
  hide3D();

  if (listeners) {
    listeners.abort();
    listeners = null;
  }
  if (resizeObserver) {
    resizeObserver.disconnect();
    resizeObserver = null;
  }

  if (planetGroup) {
    var textures = new Set();
    planetGroup.traverse(function (object) {
      if (object.geometry) object.geometry.dispose();
      if (!object.material) return;
      var materials = Array.isArray(object.material) ? object.material : [object.material];
      materials.forEach(function (material) {
        Object.keys(material).forEach(function (key) {
          var value = material[key];
          if (value && value.isTexture) textures.add(value);
        });
        material.dispose();
      });
    });
    textures.forEach(function (texture) {
      texture.dispose();
    });
  }

  if (starField) {
    scene.remove(starField);
    starField.geometry.dispose();
    starField.material.dispose();
    starField = null;
  }

  if (renderer) {
    renderer.dispose();
    if (renderer.domElement.parentNode) {
      renderer.domElement.parentNode.removeChild(renderer.domElement);
    }
    renderer = null;
  }

  labelItems = [];
  scene = null;
  camera = null;
  planetGroup = null;
  sphereMesh = null;
  started = false;
}

window.PanategwaRouteDispose = window.PanategwaRouteDispose || {};
window.PanategwaRouteDispose.map3d = dispose;

bind();
