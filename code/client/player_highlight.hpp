/*
===========================================================================
Copyright (C) 2026 FnQL contributors

This file is part of FnQL and is distributed under the terms of the GNU
General Public License version 2 or (at your option) any later version.
===========================================================================
*/

#ifndef FNQL_PLAYER_HIGHLIGHT_HPP
#define FNQL_PLAYER_HIGHLIGHT_HPP

#include "snapshot_history.hpp"

#include <algorithm>
#include <array>

namespace fnql::highlight {

// Retail qagame's configstrings on thunderstruck (TDM) put client 0 at
// 529 and client 1 at 530, with team in "t". The legacy VM uses CS_PLAYERS.
constexpr int RetailPlayers = 529;
static_assert( RetailPlayers + MAX_CLIENTS <= MAX_CONFIGSTRINGS );

enum class Color : byte { None, Red, Blue, Free, Count };
enum class Skin : byte { Other, Neutral, Red, Blue };
enum class Team : byte { Unread, Missing, Red, Blue, Spectator };
enum Pass { Rim = 1, Outline = 2 };

inline int ActivePasses( int mode, float rim, float outline, int stencilBits ) {
	return mode & ( ( rim > 0.0f ? Rim : 0 ) |
		( outline > 0.0f && stencilBits > 0 ? Outline : 0 ) );
}

inline byte ScaleAlpha( byte alpha, float intensity ) {
	if ( !( intensity > 0.0f ) ) {
		return 0;
	}
	return static_cast<byte>( std::min( 255.0f, alpha * std::min( intensity, 2.0f ) + 0.5f ) );
}

inline bool Candidate( const refEntity_t &ent ) {
	return ent.reType == RT_MODEL && !ent.customShader &&
		!( ent.renderfx & ( RF_THIRD_PERSON | RF_FIRST_PERSON | RF_DEPTHHACK | RF_CROSSHAIR ) );
}

inline Team ParseTeam( const char *value ) {
	if ( value && value[0] && !value[1] ) {
		switch ( value[0] ) {
			case '1': return Team::Red;
			case '2': return Team::Blue;
			case '3': return Team::Spectator;
		}
	}
	return Team::Missing;
}

inline Color PlayerColor( bool teamGame, Team team, Skin skin ) {
	if ( !teamGame ) return Color::Free;
	if ( team == Team::Red ) return Color::Red;
	if ( team == Team::Blue ) return Color::Blue;
	if ( team == Team::Spectator ) return Color::None;
	// Legacy recordings can lack team metadata. Bright and default skins
	// alone cannot identify a team.
	if ( skin == Skin::Red ) return Color::Red;
	if ( skin == Skin::Blue ) return Color::Blue;
	return Color::None;
}

// refEntity_t has no client number. Index only players, once per world
// scene, and share the last match across legs, torso and head. QL cgame
// uses the same interpolated lighting origin for all three. The snapshot
// position is pos.trBase (BG_PlayerStateToEntityState), not origin.
class PlayerMatcher {
public:
	PlayerMatcher( const clientActive_t &client, int time ) {
		const clSnapshot_t *current = &client.snap;
		const clSnapshot_t *next = nullptr;
		// The newest snapshot may be ahead of the frame being drawn, notably
		// during demo playback. Never interpolate across a map restart.
		for ( unsigned age = 1; time < current->serverTime && age < PACKET_BACKUP; ++age ) {
			const int number = net::RetreatSequence( client.snap.messageNum, age );
			const auto *older = snapshot::Lookup( number, client.snap.messageNum,
				client.snapshots, client.parseEntitiesNum, MAX_PARSE_ENTITIES ).snapshot;
			if ( !older ) {
				continue;
			}
			if ( ( ( older->snapFlags ^ current->snapFlags ) & SNAPFLAG_SERVERCOUNT ) ||
				older->serverTime >= current->serverTime ) {
				break;
			}
			next = current;
			current = older;
		}
		localTeam = current->ps.persistant[PERS_TEAM];
		VectorCopy( current->ps.origin, localOrigin_ );
		float fraction = 0.0f;
		if ( next && time > current->serverTime ) {
			fraction = static_cast<float>( net::CounterDistance( time, current->serverTime ) ) /
				static_cast<float>( net::CounterDistance( next->serverTime, current->serverTime ) );
		}

		// Both entity lists are sorted by number. Advance through the second
		// only as far as needed for the next player.
		auto entity = [&client]( const clSnapshot_t &snap, int offset ) -> const entityState_t & {
			return client.parseEntities[snapshot::EntityIndex( snap.parseEntitiesNum, offset, MAX_PARSE_ENTITIES - 1 )];
		};
		int j = 0;
		for ( int i = 0; i < current->numEntities && count_ < players_.size(); ++i ) {
			const entityState_t &state = entity( *current, i );
			if ( state.eType != ET_PLAYER ) {
				continue;
			}
			Player &player = players_[count_++];
			// Keep bodies and the local player in the distance test so they
			// cannot borrow a nearby living player's highlight.
			player.client = ( state.clientNum == current->ps.clientNum ||
				state.clientNum < 0 || state.clientNum >= MAX_CLIENTS ||
				state.number < 0 || state.number >= MAX_CLIENTS || ( state.eFlags & EF_DEAD ) ) ? -1 : state.clientNum;
			VectorCopy( state.pos.trBase, player.origin );
			if ( !next || !fraction || ( state.pos.trType != TR_INTERPOLATE && state.pos.trType != TR_LINEAR_STOP ) ) {
				continue;
			}
			while ( j < next->numEntities && entity( *next, j ).number < state.number ) {
				++j;
			}
			if ( j < next->numEntities ) {
				const entityState_t &future = entity( *next, j );
				if ( future.number == state.number && future.eType == ET_PLAYER && future.clientNum == state.clientNum &&
					!( ( future.eFlags ^ state.eFlags ) & EF_TELEPORT_BIT ) ) {
					vec3_t delta;
					VectorSubtract( future.pos.trBase, state.pos.trBase, delta );
					VectorMA( state.pos.trBase, fraction, delta, player.origin );
				}
			}
		}
	}

	int Match( const refEntity_t &ent ) {
		const float *origin = ( ent.renderfx & RF_LIGHTING_ORIGIN ) ? ent.lightingOrigin : ent.origin;
		if ( cached_ && VectorCompare( lastOrigin_, origin ) ) {
			return lastClient_;
		}
		VectorCopy( origin, lastOrigin_ );
		cached_ = true;
		lastClient_ = -1;

		constexpr float radius = 64.0f;
		float nearest = radius * radius;
		bool found = false;
		const float localDistance = DistanceSquared( origin, localOrigin_ );
		for ( size_t i = 0; i < count_; ++i ) {
			const float distance = DistanceSquared( origin, players_[i].origin );
			if ( distance <= nearest && distance < localDistance ) {
				lastClient_ = found && distance == nearest ? -1 : players_[i].client;
				nearest = distance;
				found = true;
			}
		}
		return lastClient_;
	}

	int localTeam;

private:
	struct Player {
		vec3_t origin;
		int client;
	};
	std::array<Player, MAX_SNAPSHOT_ENTITIES> players_;
	size_t count_ = 0;
	vec3_t localOrigin_;
	vec3_t lastOrigin_{};
	bool cached_ = false;
	int lastClient_ = -1;
};

} // namespace fnql::highlight

#endif
