//========= Copyright Valve Corporation, All rights reserved. ============//
//
// ficool2's SFM shader loader (sfm_plugins/shaderload) patches shaderapidx9 so
// compiled shaders (.vcs) are opened from the GAME search path instead of
// PLATFORM. Workshop and usermod content is on GAME, which is why SFM can do
// a straight string swap.
//
// TF2 cannot. Stock .vcs live on PLATFORM (Source SDK Base platform folder /
// platform_misc.vpk). Swapping the path id to GAME would stop those loading.
// buildsdkshaders.bat writes our shaders to <mod>/shaders/fxc, which is on
// GAME and MOD only, so the engine never sees them and the materials draw
// invisible. Mounting the mod (and its custom folders) at the head of
// PLATFORM makes the same Open() find our bytecode first and still fall
// through to the stock shaders.
//
//=============================================================================//

#include "cbase.h"
#include "filesystem.h"
#include "utlstring.h"
#include "utlvector.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static void NormalizeSearchPath( char *pPath )
{
	V_FixSlashes( pPath, '/' );
	V_strlower( pPath );
	int n = V_strlen( pPath );
	while ( n > 0 && pPath[n - 1] == '/' )
	{
		pPath[--n] = '\0';
	}
}

static bool CollectSearchPaths( const char *pPathID, bool bPacks, CUtlVector<CUtlString> &out )
{
	out.RemoveAll();

	const int kCap = 256 * 1024;
	CUtlVector<char> buf;
	buf.SetCount( kCap );
	buf[0] = '\0';
	buf[kCap - 1] = '\0';

	int n = g_pFullFileSystem->GetSearchPath( pPathID, bPacks, buf.Base(), kCap );
	if ( n <= 0 || buf[0] == '\0' )
		return false;

	char *p = buf.Base();
	while ( *p )
	{
		char *pSemi = strchr( p, ';' );
		if ( pSemi )
			*pSemi = '\0';

		if ( p[0] )
		{
			char norm[MAX_PATH];
			V_strncpy( norm, p, sizeof( norm ) );
			NormalizeSearchPath( norm );
			if ( norm[0] )
				out.AddToTail( CUtlString( norm ) );
		}

		if ( !pSemi )
			break;
		p = pSemi + 1;
	}
	return out.Count() > 0;
}

static bool PathListHas( const CUtlVector<CUtlString> &list, const char *pNorm )
{
	for ( int i = 0; i < list.Count(); i++ )
	{
		if ( !V_stricmp( list[i].Get(), pNorm ) )
			return true;
	}
	return false;
}

static bool PathIsUnderRoot( const char *pNorm, const char *pRoot )
{
	int n = V_strlen( pRoot );
	if ( n <= 0 || V_strnicmp( pNorm, pRoot, n ) != 0 )
		return false;
	return pNorm[n] == '\0' || pNorm[n] == '/';
}

//-----------------------------------------------------------------------------
// Put mod directories that actually contain shaders at the front of PLATFORM.
//-----------------------------------------------------------------------------
void TF_InstallShaderLoader( void )
{
	static bool s_bDone = false;
	if ( s_bDone )
		return;
	s_bDone = true;

	if ( !g_pFullFileSystem )
	{
		Warning( "Shader loader: filesystem not ready\n" );
		return;
	}

	char gameinfo[MAX_PATH];
	if ( !g_pFullFileSystem->RelativePathToFullPath( "gameinfo.txt", "MOD", gameinfo, sizeof( gameinfo ) ) )
	{
		Warning( "Shader loader: could not resolve mod gameinfo.txt\n" );
		return;
	}
	V_StripFilename( gameinfo );

	char modRoot[MAX_PATH];
	V_strncpy( modRoot, gameinfo, sizeof( modRoot ) );
	NormalizeSearchPath( modRoot );

	CUtlVector<CUtlString> platformPaths;
	CollectSearchPaths( "PLATFORM", false, platformPaths );

	// MOD is listed highest-priority first. Walk it backwards and insert at
	// the head so that order survives.
	CUtlVector<CUtlString> modPaths;
	CollectSearchPaths( "MOD", false, modPaths );

	int nMounted = 0;
	int nAlready = 0;
	for ( int i = modPaths.Count() - 1; i >= 0; i-- )
	{
		const char *pNorm = modPaths[i].Get();
		if ( !PathIsUnderRoot( pNorm, modRoot ) )
			continue;
		if ( PathListHas( platformPaths, pNorm ) )
		{
			nAlready++;
			continue;
		}

		// Pack files under custom/ are already mounted for GAME. AddPackFile's
		// insert position isn't specified, so only directories are attached
		// here (PATH_ADD_TO_HEAD is explicit). A custom VPK still works when
		// gameinfo lists that folder as a platform path.
		if ( V_stristr( pNorm, ".vpk" ) || V_stristr( pNorm, ".zip" ) || V_stristr( pNorm, ".bsp" ) )
			continue;

		g_pFullFileSystem->AddSearchPath( pNorm, "PLATFORM", PATH_ADD_TO_HEAD );
		platformPaths.AddToHead( CUtlString( pNorm ) );
		nMounted++;
	}

	if ( !PathListHas( platformPaths, modRoot ) )
	{
		g_pFullFileSystem->AddSearchPath( modRoot, "PLATFORM", PATH_ADD_TO_HEAD );
		nMounted++;
	}

	Msg( "Shader loader: mod shaders on PLATFORM (%d new, %d already mounted) from %s\n", nMounted, nAlready, modRoot );
}
