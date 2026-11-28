#pragma once

#include "CoreMinimal.h"

// How the remote view's video travels over UDP: the viewer sends a hello to the host's video port about once a second;
// the host streams JPEG frames to everyone who did recently. A frame is cut into pieces that each fit in one
// datagram: a header (magic, frame number, piece index, piece count; little-endian on both ends) and the bytes.
// A frame missing a piece is dropped.
namespace LanguageExchange::Multiplayer::VideoProtocol
{
	inline constexpr ANSICHAR HelloMessage[] = "LANGUAGEEXCHANGE_VIDEO_HELLO";
	inline constexpr uint32 PieceMagic = 0x3156584C;
	inline constexpr int32 PieceHeaderSizeBytes = 12;
	inline constexpr int32 MaximumPiecePayloadBytes = 1200;
	inline constexpr double HelloIntervalSeconds = 1.0;

	// The host stops streaming to a viewer it hasn't heard from for this long
	inline constexpr double ViewerTimeoutSeconds = 3.0;

	// Room for a few frames, so pieces that arrive in a burst aren't dropped
	inline constexpr int32 SocketBufferSizeBytes = 1024 * 1024;
}
