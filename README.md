# Panategwa Hub

A website about the fictional Panategwa star system, and a survival game set on one of its planets, Panategwa d.

The site shows how life could work in very different places, such as volcanic worlds and planets under thick ice.

## What is in this repo

- `Website/` - the website. Plain HTML, CSS and JavaScript.
- `Game/` - XenoTerra, a desktop survival game written in C++ with raylib 5.5.
- `Launcher/` - a small Windows launcher for the game.
- `index.html` - forwards to the website home page, so the site opens at the repo root.

## Open the website

Open `Website/main-pages/home/home-page.html` in a browser, or serve the folder with a local web server:

```
cd Website
python -m http.server 8000
```

Then open http://localhost:8000 in a browser.

The pages load JavaScript modules, so a local server works better than opening a file directly.

## Build the game

XenoTerra uses CMake and raylib. From the `Game` folder:

```
cmake -B build
cmake --build build
```

On Windows you can also use `Launcher/Start XenoTerra.bat`.
