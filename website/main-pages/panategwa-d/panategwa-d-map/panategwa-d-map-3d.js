// ========================================================
// 3D planet viewer for the Panategwa d map page
// ========================================================
// The planet is built here in JavaScript with three.js: a sphere with your
// flat map image wrapped around it. No model file is needed. To change the
// planet, just replace the map image.
//
// Drag rotates the planet, the mouse wheel zooms. The map image is also used
// as a bump map, so darker areas on the map look lower and brighter areas
// look higher.
//
// If the main map image is missing or fails to load, the tectonic plates map
// is wrapped on the sphere instead, the same way the 2D map does.
//
// The router re-imports this module on every visit and calls the dispose
// function registered on window.PanategwaRouteDispose, so the WebGL renderer
// and its loop are cleaned up when you leave the page.
import * as THREE from "../../../vendor/three/three.module.js";

var MAP_URLS = [
  "../../../images/panategwa-d-map.jpg",
  "../../../images/panategwa-d-tectonic-plates-map.jpg"
];

// The planet is a sphere of this diameter, in scene units.
var MODEL_SIZE = 4;
var SPIN_SPEED = 0.12;
var ZOOM_MIN = 3.4;
var ZOOM_MAX = 12;

var stage = null;
var container = null;
var note = null;
var renderer = null;
var scene = null;
var camera = null;
var planetGroup = null;
var frameId = 0;
var lastTime = 0;
var dragging = false;
var lastX = 0;
var lastY = 0;
var resizeObserver = null;
var listeners = null;
var active = false;
var started = false;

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

  var showButton = document.getElementById("show-3d-button");
  if (showButton) showButton.addEventListener("click", show3D);

  // The flat map buttons ("Map", "Tectonic Plates", "Plate Movement") call
  // window.showMap(). This listener closes the 3D view again.
  document.querySelectorAll('button[onclick^="showMap("]').forEach(function (button) {
    button.addEventListener("click", hide3D);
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
  loadMapTexture(textureLoader, 0);
}

function loadMapTexture(textureLoader, index) {
  if (index >= MAP_URLS.length) {
    setNote("Could not load the map image.");
    return;
  }

  textureLoader.load(
    MAP_URLS[index],
    function (texture) {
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
      var sphere = new THREE.Mesh(
        new THREE.SphereGeometry(radius, 64, 48),
        material
      );
      sphere.rotation.y = -Math.PI / 2;
      planetGroup.add(sphere);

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

      setNote("3D planet: " + MAP_URLS[index].split("/").pop());
    },
    undefined,
    function () {
      loadMapTexture(textureLoader, index + 1);
    }
  );
}

function show3D() {
  if (!stage) return;
  if (!renderer) initScene();

  container.classList.add("mode-3d");
  stage.hidden = false;
  active = true;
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

  if (renderer) {
    renderer.dispose();
    if (renderer.domElement.parentNode) {
      renderer.domElement.parentNode.removeChild(renderer.domElement);
    }
    renderer = null;
  }

  scene = null;
  camera = null;
  planetGroup = null;
  started = false;
}

window.PanategwaRouteDispose = window.PanategwaRouteDispose || {};
window.PanategwaRouteDispose.map3d = dispose;

bind();
