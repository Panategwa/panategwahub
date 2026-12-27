#pragma once
#include "game.h"
#include <string>

// Host / join shared worlds. Hosting requires a signed-in, verified
// Panategwa Hub account; the host's game keeps the world open and runs the
// server on a TCP port (Settings::hostPort).
bool MultiplayerHostWorld(Game& game, const std::string& worldName, std::string& error);
bool MultiplayerJoin(Game& game, const std::string& ip, int port, std::string& error);
void MultiplayerLeave(Game& game);

// Host only: make another connected player the host now. This host stays in
// the game and reconnects as a normal player.
void MultiplayerMakeHost(Game& game, const std::string& newHostUid);
// True while this game is reconnecting to a new host after a handoff.
bool MultiplayerIsRedirecting();

// Call every frame while in a world (and while connecting).
void MultiplayerUpdate(Game& game, float deltaTime);

void MultiplayerSendChat(Game& game, const std::string& text);
void MultiplayerKick(Game& game, const std::string& uid, bool ban);
// Called by game.cpp after the local player changes the world.
void MultiplayerLocalEvent(Game& game, const std::string& payload);

const std::string& MultiplayerGetStatus();
int MultiplayerPort();

// Local test helpers used by the --dev-* command line flags. They accept
// loopback (127.0.0.1) connections without accounts so two game windows on one
// PC can test hosting and joining.
void MultiplayerSetDevLocal(bool on, const std::string& name);
bool MultiplayerDevHost(Game& game, const std::string& worldName, bool createNew);
bool MultiplayerDevJoin(Game& game, const std::string& ip, int port);
