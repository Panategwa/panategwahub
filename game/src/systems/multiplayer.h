#pragma once
#include "game.h"
#include <string>

// Host / join shared worlds. Hosting requires a signed-in, verified
// Panategwa Hub account; the host's game keeps the world open and runs the
// server on a TCP port.
bool MultiplayerHostWorld(Game& game, const std::string& worldName, std::string& error);
bool MultiplayerJoin(Game& game, const std::string& ip, int port, std::string& error);
void MultiplayerLeave(Game& game);

// Call every frame while in a world (and while connecting).
void MultiplayerUpdate(Game& game, float deltaTime);

void MultiplayerSendChat(Game& game, const std::string& text);
void MultiplayerKick(Game& game, const std::string& uid, bool ban);
// Called by game.cpp after the local player changes the world.
void MultiplayerLocalEvent(Game& game, const std::string& payload);

const std::string& MultiplayerGetStatus();
int MultiplayerPort();
