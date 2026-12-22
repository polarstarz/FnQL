extern "C" {
#include "../code/client/client.h"
#include "../code/renderercommon/tr_player_highlight.h"
}
#include "../code/client/player_highlight.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

#define CHECK( condition ) do { if ( !( condition ) ) { \
	std::fprintf( stderr, "line %d: %s\n", __LINE__, #condition ); \
	return 1; \
} } while ( false )

using namespace fnql::highlight;

static entityState_t Player( int client, float x ) {
	entityState_t result{};
	result.number = result.clientNum = client;
	result.eType = ET_PLAYER;
	result.pos.trType = TR_INTERPOLATE;
	result.pos.trBase[0] = x;
	return result;
}

static int CheckMatching() {
	// Use the real parse ring, including the boundary between its last and first entries.
	static clientActive_t game{};
	game.snap.valid = qtrue;
	game.snap.messageNum = 17;
	game.snap.serverTime = 200;
	game.snap.ps.clientNum = 0;
	game.snap.ps.persistant[PERS_TEAM] = TEAM_RED;
	game.snap.parseEntitiesNum = MAX_PARSE_ENTITIES - 1;
	game.snap.numEntities = 4;
	game.parseEntitiesNum = MAX_PARSE_ENTITIES + 3;
	auto &live = game.parseEntities[MAX_PARSE_ENTITIES - 1];
	live = Player( 1, 300 );
	live.origin[0] = 500;
	auto &dead = game.parseEntities[0];
	dead = Player( 2, 330 );
	dead.eFlags = EF_DEAD;
	game.parseEntities[1] = Player( 3, 500 );
	game.parseEntities[1].eType = ET_MISSILE;
	game.parseEntities[2] = Player( 1, 270 );
	game.parseEntities[2].number = MAX_CLIENTS;

	PlayerMatcher players( game, 200 );
	CHECK( players.localTeam == TEAM_RED );
	refEntity_t ent{};
	ent.origin[0] = 300;
	CHECK( players.Match( ent ) == 1 );
	ent.origin[0] = 500;
	CHECK( players.Match( ent ) == -1 );
	ent.renderfx = RF_LIGHTING_ORIGIN;
	ent.lightingOrigin[0] = 300;
	CHECK( players.Match( ent ) == 1 );
	ent.origin[2] = 80;
	CHECK( players.Match( ent ) == 1 );
	for ( float x : { 0.0f, 270.0f, 315.0f, 330.0f, 500.0f, std::numeric_limits<float>::quiet_NaN() } ) {
		ent.lightingOrigin[0] = x;
		CHECK( players.Match( ent ) == -1 );
	}

	ent.lightingOrigin[0] = 300;
	game.snap.ps.origin[0] = 300;
	CHECK( PlayerMatcher( game, 200 ).Match( ent ) == -1 );
	game.snap.ps.origin[0] = 0;
	live.clientNum = 0;
	CHECK( PlayerMatcher( game, 200 ).Match( ent ) == -1 );
	live.clientNum = MAX_CLIENTS;
	CHECK( PlayerMatcher( game, 200 ).Match( ent ) == -1 );
	live.clientNum = 1;

	// Cross a dropped packet. Both endpoint positions lie outside the
	// matching radius, but the interpolated player is exactly at the tag.
	auto &old = game.snapshots[15 & PACKET_MASK];
	old = game.snap;
	old.messageNum = 15;
	old.serverTime = 100;
	old.numEntities = 1;
	old.parseEntitiesNum = MAX_PARSE_ENTITIES - 2;
	game.parseEntities[MAX_PARSE_ENTITIES - 2] = Player( 1, 100 );
	ent.lightingOrigin[0] = 200;
	CHECK( PlayerMatcher( game, 150 ).Match( ent ) == 1 );
	live.eFlags = EF_TELEPORT_BIT;
	CHECK( PlayerMatcher( game, 150 ).Match( ent ) == -1 );
	live.eFlags = 0;
	old.snapFlags = SNAPFLAG_SERVERCOUNT;
	CHECK( PlayerMatcher( game, 150 ).Match( ent ) == -1 );
	return 0;
}

static int CheckGeometry() {
	const vec3_t eye = { 0, 0, 10 };
	const vec4_t normals[] = { { 0, 0, 2, 0 }, { 3, 0, 0, 0 }, { 0, 0, 0, 0 }, { 4, 0, -3, 0 } };
	vec4_t xyz[8]{};
	xyz[1][3] = 1;
	const color4ub_t tint = { { 123, 231, 58, 180 } };
	color4ub_t colors[4]{};
	R_EnemyHighlightColor( eye, &tint, 4, xyz, normals, colors );
	CHECK( colors[0].rgba[3] == 0 );
	CHECK( colors[1].u32 == tint.u32 );
	CHECK( colors[2].rgba[3] == 0 );
	CHECK( colors[3].rgba[3] == 20 );
	CHECK( R_EnemyHighlightRimFactor( xyz[0], xyz[0], normals[1] ) == 0.0f );
	CHECK( std::fabs( R_EnemyHighlightOffset( 1.01f, 1.02f ) - 0.32f ) < 0.0001f );
	CHECK( R_EnemyHighlightOffset( 2.0f, 1.01f ) == 8.0f );
	CHECK( R_EnemyHighlightOffset( std::numeric_limits<float>::quiet_NaN(), 1.25f ) == 8.0f );
	const vec4_t *shell = R_OutlinePositions( xyz, normals, 4, 2.0f );
	CHECK( shell == xyz + 4 );
	CHECK( xyz[0][2] == 0 && xyz[1][0] == 0 );
	CHECK( shell[0][2] == 2 && shell[1][0] == 2 && shell[1][3] == 1 );
	CHECK( VectorCompare( shell[2], xyz[2] ) );
	CHECK( std::fabs( VectorLength( shell[3] ) - 2.0f ) < 0.0001f );
	return 0;
}

int main() {
	CHECK( ActivePasses( 0, 2, 2, 8 ) == 0 );
	CHECK( ActivePasses( 3, 2, 2, 0 ) == Rim );
	CHECK( ActivePasses( 3, 0, 1, 8 ) == Outline );
	CHECK( ActivePasses( 3, 1, 0, 8 ) == Rim );
	CHECK( ActivePasses( 3, 0, 0, 8 ) == 0 );
	CHECK( ActivePasses( 3, 2, 2, 8 ) == ( Rim | Outline ) );
	CHECK( ScaleAlpha( 0, 2 ) == 0 && ScaleAlpha( 112, 2 ) == 224 && ScaleAlpha( 208, 2 ) == 255 );
	CHECK( ScaleAlpha( 19, 0.5f ) == 10 && ScaleAlpha( 230, 0 ) == 0 );
	CHECK( PlayerColor( true, ParseTeam( "1" ), Skin::Neutral ) == Color::Red );
	CHECK( PlayerColor( true, ParseTeam( "2" ), Skin::Red ) == Color::Blue );
	CHECK( PlayerColor( true, ParseTeam( "3" ), Skin::Blue ) == Color::None );
	CHECK( PlayerColor( true, ParseTeam( "" ), Skin::Blue ) == Color::Blue );
	CHECK( PlayerColor( true, ParseTeam( "11" ), Skin::Neutral ) == Color::None );
	CHECK( PlayerColor( false, Team::Unread, Skin::Blue ) == Color::Free );
	refEntity_t ent{};
	ent.reType = RT_MODEL;
	CHECK( Candidate( ent ) );
	for ( int flag : { RF_THIRD_PERSON, RF_FIRST_PERSON, RF_DEPTHHACK, RF_CROSSHAIR } ) {
		ent.renderfx = flag;
		CHECK( !Candidate( ent ) );
	}
	ent.renderfx = 0;
	ent.customShader = 1;
	CHECK( !Candidate( ent ) );
	CHECK( CheckMatching() == 0 );
	CHECK( CheckGeometry() == 0 );
	return 0;
}
