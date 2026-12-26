// ========================================================
// 3D planet viewer for the Panategwa d map page
// ========================================================
// The planet is built here in JavaScript with three.js: a sphere with the
// flat map image wrapped around it. No model file is needed. To change the
// planet, just replace the map image.
//
// Height: the planet is not a perfect ball. The height is read from the map
// itself, so a new map works without any extra file:
//   - Sea and land are told apart by color (sea is teal, land is warmer).
//   - Land rises toward the middle of each island (distance from the coast).
//   - Brighter land goes a little higher, darker land a little lower.
//   - Sea sinks away from the coast, so the pale ring around the coast
//     becomes a shallow shelf.
// If an image named panategwa-d-height.jpg is put next to the map, it is
// used instead: white = highest, black = deepest, middle gray = sea level.
//
// The nation (ethnotype) links on the 2D map give the names and places. In
// the 3D view each name is drawn on a small cloth of triangles that follows
// the sphere, so the text bends around the planet and turns away at the
// edge. Click a name to open it. The flat HTML links are hidden in 3D.
//
// Drag rotates the planet, the mouse wheel zooms. The router re-imports this
// module on every visit and calls the dispose function registered on
// window.PanategwaRouteDispose, so the WebGL renderer and its loop are
// cleaned up when you leave the page.
import * as THREE from "../../../vendor/three/three.module.js";

var MAP_URL = "../../../images/panategwa-d-map.jpg";
// Optional hand-painted height image, same shape as the map.
var HEIGHT_URL = "../../../images/panategwa-d-height.jpg";

// The planet is a sphere of this diameter, in scene units.
var MODEL_SIZE = 4;
var SPIN_SPEED = 0.12;
// DEFAULT_ZOOM shows the whole sphere. ZOOM_MIN lets the camera get close to
// the surface for a near-ground view.
var DEFAULT_ZOOM = 6.5;
var ZOOM_MIN = 2.35;
var ZOOM_MAX = 14;

// Terrain settings. Change these to tune the look.
var RELIEF = 0.045;          // highest land, as a fraction of the planet radius
var SMOOTHING_PASSES = 96;   // larger = wider coast slopes and smoother hills
var DETAIL_STRENGTH = 0.08;  // how much map brightness adds small hills (0..1)
var IMAGE_SEA_LEVEL = 0.45;  // in a height image, gray below this is under water
var GRID_WIDTH = 512;        // height grid width in pixels
var LAND_THRESHOLD = 16;     // blue minus red above this (0..255) is sea

// Labels are drawn on a canvas at this many pixels per CSS pixel, then bent
// around the sphere. LABEL_LIFT keeps them a little above the ground.
var LABEL_SCALE = 4;
var LABEL_LINE = 1.3;
var LABEL_LIFT = 0.005;

var stage = null;
var container = null;
var note = null;
var renderer = null;
var scene = null;
var camera = null;
var planetGroup = null;
var sphereMesh = null;
var labelItems = [];
var labelMeshes = [];
var heightField = null;
var pendingMapTexture = null;
var customHeightImage = null;
var frameId = 0;
var lastTime = 0;
var dragging = false;
var pointerMoved = false;
var pointerDownX = 0;
var pointerDownY = 0;
var lastX = 0;
var lastY = 0;
var activePointers = new Map();
var pinchDistance = 0;
var resizeObserver = null;
var listeners = null;
var starField = null;
var showButton = null;
var resetButton = null;
var mapButtons = [];
var active = false;
var started = false;

var raycaster = new THREE.Raycaster();
var pointerNdc = new THREE.Vector2();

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

  resetButton = document.getElementById("planet-3d-reset");
  if (resetButton) resetButton.addEventListener("click", resetView);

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
// percentages of the .container box) and keeps it as a fraction 0..1, plus
// the box size those percentages refer to.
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
      baseWidth: width,
      baseHeight: height
    });
  });
}

// Marks the button of the view that is showing.
function setActiveButton(activeButton) {
  if (showButton) showButton.classList.toggle("is-active", activeButton === showButton);
  mapButtons.forEach(function (button) {
    button.classList.toggle("is-active", activeButton === button);
  });
}

function initScene() {
  renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true });
  renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
  renderer.outputColorSpace = THREE.SRGBColorSpace;
  stage.insertBefore(renderer.domElement, note);

  scene = new THREE.Scene();
  camera = new THREE.PerspectiveCamera(40, 1, 0.1, 100);
  camera.position.set(0, 0, DEFAULT_ZOOM);

  scene.add(new THREE.HemisphereLight(0xffffff, 0x1e293b, 1.15));
  var sun = new THREE.DirectionalLight(0xffffff, 2.4);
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
  canvas.addEventListener("dblclick", resetView, { signal: listeners.signal });
  canvas.addEventListener("pointercancel", onPointerCancel, { signal: listeners.signal });
  window.addEventListener("keydown", onKeyDown, { signal: listeners.signal });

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

  var mapDone = false;
  var heightChecked = false;

  function tryBuild() {
    if (!mapDone || !heightChecked) return;
    if (pendingMapTexture) onMapTexture(pendingMapTexture);
  }

  new THREE.TextureLoader().load(
    MAP_URL,
    function (texture) {
      pendingMapTexture = texture;
      mapDone = true;
      tryBuild();
    },
    undefined,
    function () {
      setNote("Could not load the map image.");
    }
  );

  // Try the optional height image. A missing file is normal: the height is
  // then read from the map colors.
  var heightImage = new Image();
  heightImage.onload = function () {
    customHeightImage = heightImage;
    heightChecked = true;
    tryBuild();
  };
  heightImage.onerror = function () {
    customHeightImage = null;
    heightChecked = true;
    tryBuild();
  };
  heightImage.src = HEIGHT_URL;
}

// ========================================================
// Height from the image
// ========================================================

function clamp(value, low, high) {
  return Math.min(high, Math.max(low, value));
}

function smoothstep(edge0, edge1, value) {
  var t = clamp((value - edge0) / (edge1 - edge0), 0, 1);
  return t * t * (3 - 2 * t);
}

function wrap01(value) {
  return value - Math.floor(value);
}

// A small [1 2 1] blur, done left-right then up-down, with the sides wrapped
// so the seam of the map has no cliff. Repeating it grows the land inward:
// a point deep inside an island keeps a value near 1, a coast point near 0.5.
function blurWrapped(values, width, height, passes) {
  var other = new Float32Array(width * height);
  for (var pass = 0; pass < passes; pass++) {
    var y, x, row;
    for (y = 0; y < height; y++) {
      row = y * width;
      for (x = 0; x < width; x++) {
        var left = values[row + (x === 0 ? width - 1 : x - 1)];
        var mid = values[row + x];
        var right = values[row + (x === width - 1 ? 0 : x + 1)];
        other[row + x] = (left + mid * 2 + right) * 0.25;
      }
    }
    for (y = 0; y < height; y++) {
      var up = (y === 0 ? 0 : y - 1) * width;
      var here = y * width;
      var down = (y === height - 1 ? height - 1 : y + 1) * width;
      for (x = 0; x < width; x++) {
        values[here + x] = (other[up + x] + other[here + x] * 2 + other[down + x]) * 0.25;
      }
    }
  }
  return values;
}

// Makes a height grid from the map image, or from the height image when one
// was given. Result: height in units where 0 = sea level, 1 = highest land,
// about -0.3 = deepest sea. Row 0 is the top of the image.
function readHeightField(mapImage, heightImage) {
  var source = heightImage || mapImage;
  var gw = Math.max(64, Math.round(GRID_WIDTH));
  var gh = Math.max(32, Math.round(gw * source.height / source.width));

  var canvas = document.createElement("canvas");
  canvas.width = gw;
  canvas.height = gh;
  var ctx = canvas.getContext("2d", { willReadFrequently: true });
  ctx.drawImage(source, 0, 0, gw, gh);
  var pixels = ctx.getImageData(0, 0, gw, gh).data;

  var count = gw * gh;
  var data = new Float32Array(count);
  var i;

  if (heightImage) {
    // Hand-painted height image: brightness is the height.
    for (i = 0; i < count; i++) {
      var lumImage = (0.299 * pixels[i * 4] + 0.587 * pixels[i * 4 + 1] + 0.114 * pixels[i * 4 + 2]) / 255;
      if (lumImage <= IMAGE_SEA_LEVEL) {
        data[i] = -0.3 * (1 - lumImage / IMAGE_SEA_LEVEL);
      } else {
        data[i] = (lumImage - IMAGE_SEA_LEVEL) / (1 - IMAGE_SEA_LEVEL);
      }
    }
    return { data: data, width: gw, height: gh };
  }

  var land = new Float32Array(count);
  var detail = new Float32Array(count);
  for (i = 0; i < count; i++) {
    var r = pixels[i * 4];
    var g = pixels[i * 4 + 1];
    var b = pixels[i * 4 + 2];
    land[i] = (b - r) < LAND_THRESHOLD ? 1 : 0;
    var lum = (0.299 * r + 0.587 * g + 0.114 * b) / 255;
    detail[i] = clamp((lum - 0.36) / 0.28, 0, 1);
  }

  var grown = blurWrapped(land, gw, gh, SMOOTHING_PASSES);

  for (i = 0; i < count; i++) {
    var isLand = (pixels[i * 4 + 2] - pixels[i * 4]) < LAND_THRESHOLD;
    var nearness = grown[i];
    if (isLand) {
      var inland = smoothstep(0.52, 0.95, nearness);
      // The coast starts low (no tall cliff at the water), the middle of the
      // island rises, and brightness adds small hills mostly inland.
      data[i] = 0.07 + 0.71 * inland + DETAIL_STRENGTH * detail[i] * (0.3 + 0.7 * inland);
    } else {
      var depth = smoothstep(0.52, 0.95, 1 - nearness);
      data[i] = -0.30 * depth;
    }
  }

  return { data: data, width: gw, height: gh };
}

// Reads the height at (u, v), where u runs left to right 0..1 and v runs top
// to bottom 0..1, like the map image. Smoothly blends the four nearest cells.
function sampleHeight(field, u, v) {
  if (!field) return 0;
  var width = field.width;
  var height = field.height;
  var fx = wrap01(u) * width - 0.5;
  var x0 = Math.floor(fx);
  var tx = fx - x0;
  var x1 = x0 + 1;
  x0 = ((x0 % width) + width) % width;
  x1 = ((x1 % width) + width) % width;

  var fy = clamp(v, 0, 1) * (height - 1);
  var y0 = Math.floor(fy);
  var ty = fy - y0;
  var y1 = Math.min(height - 1, y0 + 1);

  var data = field.data;
  var top = data[y0 * width + x0] * (1 - tx) + data[y0 * width + x1] * tx;
  var bottom = data[y1 * width + x0] * (1 - tx) + data[y1 * width + x1] * tx;
  return top * (1 - ty) + bottom * ty;
}

// Builds two textures from the height grid:
//   - a normal map, which makes the light hit the slopes in a crisp way;
//   - a roughness map, which makes the sea smooth and shiny and the land matte.
function buildTerrainMaps(field, radius) {
  var width = field.width;
  var height = field.height;
  var data = field.data;
  var normalData = new Uint8Array(width * height * 4);
  var roughData = new Uint8Array(width * height * 4);

  // Converts a height step between two pixels into a slope in world units.
  var worldPerPixel = (2 * Math.PI * radius) / width;
  var slopeScale = 0.5 * (RELIEF * radius) / worldPerPixel;

  for (var y = 0; y < height; y++) {
    var rowUp = (y > 0 ? y - 1 : 0) * width;
    var row = y * width;
    var rowDown = (y < height - 1 ? y + 1 : height - 1) * width;
    for (var x = 0; x < width; x++) {
      var xl = x === 0 ? width - 1 : x - 1;
      var xr = x === width - 1 ? 0 : x + 1;

      // u grows to the right, v grows upward (row goes down). A height that
      // grows to the right tilts the normal to the left, and so on.
      var nx = -(data[row + xr] - data[row + xl]) * slopeScale;
      var ny = -(data[rowUp + x] - data[rowDown + x]) * slopeScale;
      var nz = 1;
      var length = Math.sqrt(nx * nx + ny * ny + nz * nz) || 1;

      // Texture data starts at the bottom row, so the image rows are flipped.
      var i = ((height - 1 - y) * width + x) * 4;
      normalData[i] = Math.round((nx / length * 0.5 + 0.5) * 255);
      normalData[i + 1] = Math.round((ny / length * 0.5 + 0.5) * 255);
      normalData[i + 2] = Math.round((nz / length * 0.5 + 0.5) * 255);
      normalData[i + 3] = 255;

      var rough = data[row + x] > 0.001 ? 255 : 90;
      roughData[i] = rough;
      roughData[i + 1] = rough;
      roughData[i + 2] = rough;
      roughData[i + 3] = 255;
    }
  }

  var anisotropy = renderer.capabilities.getMaxAnisotropy();

  var normalTexture = new THREE.DataTexture(normalData, width, height, THREE.RGBAFormat);
  normalTexture.wrapS = THREE.RepeatWrapping;
  normalTexture.magFilter = THREE.LinearFilter;
  normalTexture.minFilter = THREE.LinearFilter;
  normalTexture.generateMipmaps = false;
  normalTexture.anisotropy = anisotropy;
  normalTexture.needsUpdate = true;

  var roughTexture = new THREE.DataTexture(roughData, width, height, THREE.RGBAFormat);
  roughTexture.wrapS = THREE.RepeatWrapping;
  roughTexture.magFilter = THREE.LinearFilter;
  roughTexture.minFilter = THREE.LinearFilter;
  roughTexture.generateMipmaps = false;
  roughTexture.anisotropy = anisotropy;
  roughTexture.needsUpdate = true;

  return { normal: normalTexture, roughness: roughTexture };
}

// Moves each point of the sphere out or in by the height at its image place.
function displaceSphere(geometry, radius, field) {
  var position = geometry.attributes.position;
  var uv = geometry.attributes.uv;
  for (var i = 0; i < position.count; i++) {
    var u = uv.getX(i);
    var v = 1 - uv.getY(i); // uv.y is 1 at the top of the image
    var scale = 1 + sampleHeight(field, u, v) * RELIEF;
    position.setXYZ(
      i,
      position.getX(i) * scale,
      position.getY(i) * scale,
      position.getZ(i) * scale
    );
  }
  position.needsUpdate = true;
  geometry.computeVertexNormals();
  geometry.computeBoundingSphere();
}

// ========================================================
// Planet
// ========================================================

function onMapTexture(texture) {
  texture.colorSpace = THREE.SRGBColorSpace;
  texture.anisotropy = renderer.capabilities.getMaxAnisotropy();

  var radius = MODEL_SIZE / 2;
  heightField = readHeightField(texture.image, customHeightImage);
  var terrainMaps = buildTerrainMaps(heightField, radius);

  var material = new THREE.MeshStandardMaterial({
    map: texture,
    normalMap: terrainMaps.normal,
    roughnessMap: terrainMaps.roughness,
    roughness: 1,
    metalness: 0
  });

  var geometry = new THREE.SphereGeometry(radius, 160, 120);
  displaceSphere(geometry, radius, heightField);

  sphereMesh = new THREE.Mesh(geometry, material);
  sphereMesh.rotation.y = -Math.PI / 2;
  planetGroup.add(sphereMesh);

  // A few faint stars far behind the planet, so space does not look empty.
  addStars();

  // A thin glowing shell just outside the highest peaks, like an atmosphere.
  var glow = new THREE.Mesh(
    new THREE.SphereGeometry(radius * 1.055, 48, 32),
    new THREE.MeshBasicMaterial({
      color: 0x6fb7ff,
      transparent: true,
      opacity: 0.09,
      blending: THREE.AdditiveBlending,
      side: THREE.BackSide,
      depthWrite: false
    })
  );
  planetGroup.add(glow);

  setNote("");

  // Draw the nation names after the Rubik font is ready, so the text is
  // measured and drawn with the right shapes.
  waitForFonts(function () {
    if (sphereMesh) buildLabelMeshes(radius);
  });
}

function waitForFonts(callback) {
  if (document.fonts && document.fonts.ready) {
    document.fonts.ready.then(callback, callback);
  } else {
    callback();
  }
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

// ========================================================
// Nation names bent around the planet
// ========================================================

function buildLabelMeshes(radius) {
  if (!sphereMesh || !heightField || labelMeshes.length) return;
  labelItems.forEach(function (item) {
    var mesh = buildLabelMesh(item, radius);
    if (!mesh) return;
    sphereMesh.add(mesh);
    labelMeshes.push(mesh);
  });
}

// Makes one name: the text is drawn on a canvas, and a small curved piece of
// sphere with the size and place of that canvas (from the flat map CSS) is
// built from triangles. The canvas becomes the texture of that piece, so the
// name lies on the planet and bends with it.
function buildLabelMesh(item, radius) {
  var el = item.el;
  var text = (el.textContent || "").trim();
  if (!text) return null;

  var style = window.getComputedStyle(el);
  var fontSize = parseFloat(style.fontSize) || 13;
  var fontWeight = style.fontWeight || "700";
  var fontStyle = style.fontStyle || "normal";
  var fontFamily = style.fontFamily || "Rubik, sans-serif";
  // The flat labels have padding inside their clickable box. Keep it, so a
  // name sits at the same place (text offset from the point) as on the map.
  var padLeft = parseFloat(style.paddingLeft) || 0;
  var padRight = parseFloat(style.paddingRight) || 0;
  var padTop = parseFloat(style.paddingTop) || 0;
  var padBottom = parseFloat(style.paddingBottom) || 0;

  var s = LABEL_SCALE;
  var font = fontStyle + " " + fontWeight + " " + (fontSize * s) + "px " + fontFamily;
  var probe = document.createElement("canvas").getContext("2d");
  probe.font = font;
  var textWidth = probe.measureText(text).width;
  var lineHeight = fontSize * LABEL_LINE;

  var canvas = document.createElement("canvas");
  canvas.width = Math.ceil((padLeft + padRight) * s + textWidth);
  canvas.height = Math.ceil((padTop + padBottom) * s + lineHeight * s);
  var ctx = canvas.getContext("2d");
  ctx.font = font;
  ctx.textBaseline = "middle";
  var textX = padLeft * s;
  var textY = (padTop + lineHeight / 2) * s;
  // A soft white glow keeps the name readable over dark and light land.
  ctx.fillStyle = "#111111";
  ctx.shadowColor = "rgba(255, 255, 255, 0.95)";
  ctx.shadowBlur = 4 * s;
  ctx.fillText(text, textX, textY);
  ctx.fillText(text, textX, textY);
  ctx.shadowBlur = 0;
  ctx.fillText(text, textX, textY);

  var labelTexture = new THREE.CanvasTexture(canvas);
  labelTexture.colorSpace = THREE.SRGBColorSpace;
  labelTexture.anisotropy = renderer.capabilities.getMaxAnisotropy();

  // Size of the name on the flat map, as a fraction of the map width / height.
  var du = canvas.width / s / item.baseWidth;
  var dv = canvas.height / s / item.baseHeight;
  var segX = Math.max(24, Math.ceil(du * 220));
  var segY = Math.max(6, Math.ceil(dv * 220));
  var cols = segX + 1;
  var rows = segY + 1;
  var positions = new Float32Array(cols * rows * 3);
  var uvs = new Float32Array(cols * rows * 2);
  var indices = [];
  var lift = radius * LABEL_LIFT;
  var p = 0;
  var t = 0;
  var i;
  var j;

  // Same mapping as THREE.SphereGeometry and the displaced sphere: u runs
  // left to right around the planet, v runs from the top pole to the bottom.
  for (j = 0; j < rows; j++) {
    var fv = j / segY;
    for (i = 0; i < cols; i++) {
      var fu = i / segX;
      var u = item.u + du * fu;
      var v = item.v + dv * fv;
      var r = radius * (1 + sampleHeight(heightField, u, v) * RELIEF) + lift;
      var phi = u * Math.PI * 2;
      var theta = clamp(v, 0, 1) * Math.PI;
      var sinTheta = Math.sin(theta);
      positions[p++] = -r * Math.cos(phi) * sinTheta;
      positions[p++] = r * Math.cos(theta);
      positions[p++] = r * Math.sin(phi) * sinTheta;
      uvs[t++] = fu;
      uvs[t++] = 1 - fv;
    }
  }

  for (j = 0; j < segY; j++) {
    for (i = 0; i < segX; i++) {
      var a = j * cols + i;
      var b = a + 1;
      var c = a + cols;
      var d = c + 1;
      indices.push(a, c, b, b, c, d);
    }
  }

  var geometry = new THREE.BufferGeometry();
  geometry.setAttribute("position", new THREE.BufferAttribute(positions, 3));
  geometry.setAttribute("uv", new THREE.BufferAttribute(uvs, 2));
  geometry.setIndex(indices);
  geometry.computeBoundingSphere();

  var material = new THREE.MeshBasicMaterial({
    map: labelTexture,
    transparent: true,
    depthWrite: false,
    side: THREE.FrontSide
  });

  var mesh = new THREE.Mesh(geometry, material);
  mesh.renderOrder = 3;
  mesh.userData.href = el.getAttribute("href");
  return mesh;
}

// Which name is under the mouse? The planet itself blocks names on the far
// side, so a hidden name behind the globe is never picked.
function pickLabel(event) {
  if (!labelMeshes.length || !camera || !renderer) return null;
  var rect = renderer.domElement.getBoundingClientRect();
  if (
    event.clientX < rect.left || event.clientX > rect.right ||
    event.clientY < rect.top || event.clientY > rect.bottom
  ) return null;

  pointerNdc.x = ((event.clientX - rect.left) / rect.width) * 2 - 1;
  pointerNdc.y = -((event.clientY - rect.top) / rect.height) * 2 + 1;
  raycaster.setFromCamera(pointerNdc, camera);

  var hits = raycaster.intersectObjects(labelMeshes, false);
  if (!hits.length) return null;
  var globeHits = raycaster.intersectObject(sphereMesh, false);
  if (globeHits.length && globeHits[0].distance < hits[0].distance - 0.01) return null;
  return hits[0].object;
}

function goToLabel(mesh) {
  var href = mesh.userData.href;
  if (!href) return;
  // Use the site router when it is there, so music and the sidebar stay.
  if (typeof window.PanategwaNavigate === "function") window.PanategwaNavigate(href);
  else window.location.href = href;
}

// ========================================================
// Showing, hiding, input
// ========================================================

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
  activePointers.clear();
  pinchDistance = 0;
  if (container) container.classList.remove("mode-3d");
  stage.hidden = true;
  if (renderer) renderer.domElement.style.cursor = "";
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
  renderer.render(scene, camera);
}

function onPointerDown(event) {
  if (!active || event.button !== 0) return;
  activePointers.set(event.pointerId, { x: event.clientX, y: event.clientY });
  if (activePointers.size === 2) {
    // A second finger starts a pinch zoom instead of a turn.
    pinchDistance = pointerDistance();
    dragging = false;
    if (renderer.domElement.setPointerCapture) {
      try {
        renderer.domElement.setPointerCapture(event.pointerId);
      } catch (error) {}
    }
    return;
  }
  if (activePointers.size > 2) return;
  dragging = true;
  pointerMoved = false;
  pointerDownX = event.clientX;
  pointerDownY = event.clientY;
  lastX = event.clientX;
  lastY = event.clientY;
  if (renderer.domElement.setPointerCapture) {
    try {
      renderer.domElement.setPointerCapture(event.pointerId);
    } catch (error) {
      // A pointer that is already gone (or a test event) cannot be captured.
    }
  }
}

function pointerDistance() {
  var points = Array.from(activePointers.values());
  if (points.length < 2) return 0;
  var dx = points[0].x - points[1].x;
  var dy = points[0].y - points[1].y;
  return Math.sqrt(dx * dx + dy * dy);
}

function zoomBy(factor) {
  if (!camera) return;
  camera.position.z = clamp(camera.position.z * factor, ZOOM_MIN, ZOOM_MAX);
}

function resetView() {
  if (camera) camera.position.set(0, 0, DEFAULT_ZOOM);
  if (planetGroup) planetGroup.rotation.set(0, 0, 0);
  if (renderer) renderer.domElement.style.cursor = "";
}

function onKeyDown(event) {
  if (!active || event.defaultPrevented) return;
  if (event.ctrlKey || event.metaKey || event.altKey) return;
  var target = event.target;
  if (target && (target.tagName === "INPUT" || target.tagName === "TEXTAREA" || target.isContentEditable)) return;
  if (event.key === "r" || event.key === "R") {
    resetView();
  } else if (event.key === "+" || event.key === "=") {
    zoomBy(0.85);
  } else if (event.key === "-" || event.key === "_") {
    zoomBy(1.18);
  }
}

function onPointerMove(event) {
  if (!active || !renderer || !planetGroup) return;

  if (activePointers.has(event.pointerId)) {
    activePointers.set(event.pointerId, { x: event.clientX, y: event.clientY });
  }

  if (activePointers.size === 2 && camera) {
    var distance = pointerDistance();
    if (pinchDistance > 0 && distance > 0) {
      zoomBy(pinchDistance / distance);
    }
    pinchDistance = distance;
    pointerMoved = true;
    return;
  }

  if (!dragging) {
    // Show a hand cursor over a name, like the links on the flat map.
    if (labelMeshes.length) {
      renderer.domElement.style.cursor = pickLabel(event) ? "pointer" : "";
    }
    return;
  }

  var dx = event.clientX - lastX;
  var dy = event.clientY - lastY;
  if (
    Math.abs(event.clientX - pointerDownX) > 4 ||
    Math.abs(event.clientY - pointerDownY) > 4
  ) {
    pointerMoved = true;
  }
  lastX = event.clientX;
  lastY = event.clientY;

  // No limit on either axis: the planet can turn all the way around, over the
  // top and bottom too.
  planetGroup.rotation.y += dx * 0.006;
  planetGroup.rotation.x += dy * 0.004;
}

function onPointerUp(event) {
  activePointers.delete(event.pointerId);
  if (activePointers.size < 2) pinchDistance = 0;
  if (!active) {
    dragging = false;
    return;
  }
  var wasDragging = dragging;
  if (activePointers.size > 0) {
    // Another finger is still down, so this lift is not a click.
    dragging = false;
    pointerMoved = true;
    return;
  }
  dragging = false;
  // A click (no drag) on a name opens it.
  if (!wasDragging || pointerMoved) return;
  var hit = pickLabel(event);
  if (hit) goToLabel(hit);
}

function onPointerCancel(event) {
  activePointers.delete(event.pointerId);
  if (activePointers.size < 2) pinchDistance = 0;
  dragging = false;
}

function onWheel(event) {
  if (!active || !camera) return;
  event.preventDefault();
  zoomBy(Math.exp(clamp(event.deltaY, -300, 300) * 0.0014));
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
  labelMeshes = [];
  resetButton = null;
  activePointers.clear();
  pinchDistance = 0;
  heightField = null;
  pendingMapTexture = null;
  customHeightImage = null;
  scene = null;
  camera = null;
  planetGroup = null;
  sphereMesh = null;
  started = false;
}

window.PanategwaRouteDispose = window.PanategwaRouteDispose || {};
window.PanategwaRouteDispose.map3d = dispose;

bind();
