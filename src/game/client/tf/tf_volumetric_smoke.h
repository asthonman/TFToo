//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Volumetric smoke. The motion is Admer456's halflife-smoke cloud:
// particles billow, grow, rise as they die, and bullets or blasts tear holes.
//
//=============================================================================//
#ifndef TF_VOLUMETRIC_SMOKE_H
#define TF_VOLUMETRIC_SMOKE_H
#ifdef _WIN32
#pragma once
#endif

class C_BaseEntity;

void VolumetricSmoke_Spawn( const Vector &origin, float radius, float particleSize, float life, const Vector &color, C_BaseEntity *pAnchor );
void VolumetricSmoke_Emit( C_BaseEntity *pAnchor, const Vector &origin, const Vector &velocity, int count, const Vector &color, float life );
void VolumetricSmoke_TraceBullet( const Vector &start, const Vector &end, float force );
void VolumetricSmoke_Push( const Vector &origin, float radius, float force );

#endif
