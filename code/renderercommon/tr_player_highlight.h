/*
===========================================================================
Copyright (C) 2026 FnQL contributors

This file is part of FnQL and is distributed under the terms of the GNU
General Public License version 2 or (at your option) any later version.
===========================================================================
*/

#ifndef TR_PLAYER_HIGHLIGHT_H
#define TR_PLAYER_HIGHLIGHT_H

#include <float.h>
#include <math.h>

static ID_INLINE float R_EnemyHighlightOffset( float scale, float fallbackScale ) {
	if ( !( scale > 1.0f ) ) {
		scale = fallbackScale;
	}
	if ( scale < 1.001f ) {
		scale = 1.001f;
	} else if ( scale > 1.25f ) {
		scale = 1.25f;
	}
	return ( scale - 1.0f ) * 32.0f;
}

// Evaluate the existing squared grazing-angle falloff with one normalization.
// Interpolated normals need not be unit length. A degenerate vertex must not
// turn into a fully lit spot or feed NaN to the byte conversion.
static ID_INLINE float R_EnemyHighlightRimFactor( const vec3_t eye, const vec4_t position, const vec4_t normal ) {
	vec3_t view;
	float lengthSq, facing, rim;

	VectorSubtract( eye, position, view );
	lengthSq = DotProduct( view, view ) * DotProduct( normal, normal );
	if ( !( lengthSq > 0.0f && lengthSq <= FLT_MAX ) ) {
		return 0.0f;
	}
	facing = fabsf( DotProduct( view, normal ) ) / sqrtf( lengthSq );
	rim = 1.0f - facing * ( 1.0f / 0.90f );
	return rim > 0.0f ? rim * rim : 0.0f;
}

static ID_INLINE void R_EnemyHighlightColor( const vec3_t eye, const color4ub_t *color, int count,
	const vec4_t *xyz, const vec4_t *normals, color4ub_t *out ) {
	int i;
	for ( i = 0; i < count; ++i ) {
		const float rim = R_EnemyHighlightRimFactor( eye, xyz[i], normals[i] );
		out[i] = *color;
		out[i].rgba[3] = (byte)( color->rgba[3] * rim + 0.5f );
	}
}

// MD3 parts have different tag pivots. Expand along the surface normals
// into the spare half of tess.xyz reserved for shadow geometry. Leave the
// original positions intact for the stencil clear and any debugging draws.
static ID_INLINE vec4_t *R_OutlinePositions( vec4_t *xyz, const vec4_t *normals, int count, float offset ) {
	vec4_t *shell = xyz + count;
	int i;
	for ( i = 0; i < count; ++i ) {
		const float lengthSq = DotProduct( normals[i], normals[i] );
		if ( lengthSq > 0.0f && lengthSq <= FLT_MAX ) {
			const float scale = offset / sqrtf( lengthSq );
			VectorMA( xyz[i], scale, normals[i], shell[i] );
			shell[i][3] = xyz[i][3];
		} else {
			Vector4Copy( xyz[i], shell[i] );
		}
	}
	return shell;
}

#endif
