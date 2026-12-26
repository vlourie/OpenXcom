#pragma once
/*
 * Copyright 2010-2016 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */
#include <SDL_rwops.h>
#include <SDL_mixer.h>
#include <string>
#include <memory>

namespace OpenXcom
{

/**
 * Container for sound effects.
 * Handles loading and playing various formats through SDL_mixer.
 */
class Sound
{
public:
	struct UniqueSoundDeleter
	{
		void operator()(Mix_Chunk*);
	};

	using UniqueSoundPtr = std::unique_ptr<Mix_Chunk, UniqueSoundDeleter>;

	/// Smart pointer for for Mix_Chunk.
	static UniqueSoundPtr NewSound(Mix_Chunk* sound);

private:
	// decoded when first played (loadLater): a voice pack's ~18 thousand clips decoded at start took 2.8 GB
	mutable UniqueSoundPtr _sound;
	mutable std::string _later;
	/// The sound's data, decoding the file of loadLater first.
	Mix_Chunk *chunk() const;

public:
	/// Creates a blank sound effect.
	Sound() = default;
	/// Cleans up the sound effect.
	~Sound() = default;
	/// Move sound to another place.
	Sound(Sound&& other) = default;
	/// Move assignment
	Sound& operator=(Sound&& other) = default;

	/// Loads sound from the specified file.
	void load(const std::string &filename);
	/// Loads sound from SDL_RWops
	void load(SDL_RWops *rw);
	/// Remembers the file and decodes it when the sound is first played.
	void loadLater(const std::string &filename);
	/// Decodes the file of loadLater now instead of at the first play.
	void warm() const;
	/// Plays the sound.
	void play(int channel = -1, int angle = 0, int distance = 0) const;
	/// Plays it as a shot: with oxceHdShotCut the same sound still playing (the shot before) fades out first.
	void playShot(int angle) const;
	/// Remembers the volume Game::setVolume gave the sound channels (playChunk gives it to each sound).
	static void setChannelVolume(int volume);
	/// Starts a sound on a channel, a sound channel at the volume of setChannelVolume.
	static int playChunk(int channel, Mix_Chunk *sound, int loops);
	/// Stops all sounds.
	static void stop();
	/// Plays the sound repeatedly.
	void loop();
	/// Stops the looping sound effect.
	void stopLoop();
};

}
