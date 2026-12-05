//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Writes a second detail layer onto cosmetic, weapon, and map physics-prop
// materials so GelCoat can tint propulsion gel and
// repulsion gel. VMTs that already exist as loose files in the mod materials
// folder are left alone. Generated copies are written to that same folder,
// under the path they had inside the VPK (materials/...), so they can be
// committed. A scan cache lives at gelcoat_processed.txt and is gitignored.
//
//=============================================================================//

#include "cbase.h"
#include "filesystem.h"
#include "igamesystem.h"
#include "cliententitylist.h"
#include "cdll_int.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/imaterialsystem.h"
#include "texture_group_names.h"
#include "studio.h"
#include "econ_item_system.h"
#include "tier1/utlbuffer.h"
#include "tier1/utlhashtable.h"
#include "tier1/utlstring.h"
#include "tier1/utlvector.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static ConVar tf_gelcoat_updater( "tf_gelcoat_updater", "1", FCVAR_ARCHIVE,
	"On launch, write gel-coat detail overrides for cosmetics and weapons. On map load, do the same for physics props." );

enum
{
	GEL_PATCH_FAIL = 0,
	GEL_PATCH_SKIP,
	GEL_PATCH_ALREADY,
	GEL_PATCH_REDIRECT,
	GEL_PATCH_OK,
};

static const char s_GelDetailKeys[] =
	"\n\t\"$detail2\" \"paint/prop_paint\""
	"\n\t\"$detailScale2\" \"1\""
	"\n\t\"$detailblendmode2\" \"2\""
	"\n\t\"$detailtint2\" \"[ 0 0 0 ]\""
	"\n\t\"$detailblendfactor2\" \"0\"\n";

static const char s_GelProxyInProxies[] =
	"\n\t\t\"GelCoatAlpha\"\n\t\t{\n\t\t\t\"resultVar\" \"$detailblendfactor2\"\n\t\t}\n"
	"\t\t\"GelCoatTint\"\n\t\t{\n\t\t\t\"resultVar\" \"$detailtint2\"\n\t\t}\n";

static const char s_GelProxyBlock[] =
	"\n\t\"Proxies\"\n\t{\n"
	"\t\t\"GelCoatAlpha\"\n\t\t{\n\t\t\t\"resultVar\" \"$detailblendfactor2\"\n\t\t}\n"
	"\t\t\"GelCoatTint\"\n\t\t{\n\t\t\t\"resultVar\" \"$detailtint2\"\n\t\t}\n"
	"\t}\n";

static bool Gel_IsIdentChar( char c )
{
	return ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '_';
}

static int Gel_SkipWsComments( const char *s, int n, int i )
{
	while ( i < n )
	{
		if ( s[i] == '/' && i + 1 < n && s[i + 1] == '/' )
		{
			while ( i < n && s[i] != '\n' )
				++i;
			continue;
		}
		if ( s[i] == '/' && i + 1 < n && s[i + 1] == '*' )
		{
			i += 2;
			while ( i + 1 < n && !( s[i] == '*' && s[i + 1] == '/' ) )
				++i;
			if ( i + 1 < n )
				i += 2;
			else
				i = n;
			continue;
		}
		if ( s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n' )
		{
			++i;
			continue;
		}
		break;
	}
	return i;
}

static bool Gel_ReadQuoted( const char *s, int n, int &i, char *out, int outSize )
{
	i = Gel_SkipWsComments( s, n, i );
	if ( i >= n || s[i] != '"' || outSize <= 0 )
		return false;
	++i;
	int o = 0;
	while ( i < n && s[i] != '"' )
	{
		char c = s[i];
		if ( c == '\\' && i + 1 < n )
		{
			c = s[i + 1];
			++i;
		}
		if ( o < outSize - 1 )
			out[o++] = c;
		++i;
	}
	if ( i >= n || s[i] != '"' )
		return false;
	++i;
	out[o] = 0;
	return true;
}

static bool Gel_ReadIdent( const char *s, int n, int &i, char *out, int outSize )
{
	i = Gel_SkipWsComments( s, n, i );
	if ( i >= n || outSize <= 0 )
		return false;
	if ( s[i] == '"' )
		return Gel_ReadQuoted( s, n, i, out, outSize );
	if ( !Gel_IsIdentChar( s[i] ) )
		return false;
	int o = 0;
	while ( i < n && Gel_IsIdentChar( s[i] ) )
	{
		if ( o < outSize - 1 )
			out[o++] = s[i];
		++i;
	}
	out[o] = 0;
	return o > 0;
}

static bool Gel_HasToken( const char *s, int n, const char *token )
{
	int tlen = V_strlen( token );
	int i = 0;
	while ( i < n )
	{
		if ( s[i] == '/' && i + 1 < n && s[i + 1] == '/' )
		{
			while ( i < n && s[i] != '\n' )
				++i;
			continue;
		}
		if ( s[i] == '/' && i + 1 < n && s[i + 1] == '*' )
		{
			i += 2;
			while ( i + 1 < n && !( s[i] == '*' && s[i + 1] == '/' ) )
				++i;
			if ( i + 1 < n )
				i += 2;
			else
				i = n;
			continue;
		}
		if ( i + tlen <= n && V_strncmp( s + i, token, tlen ) == 0 )
		{
			char before = ( i > 0 ) ? s[i - 1] : ' ';
			char after = ( i + tlen < n ) ? s[i + tlen] : ' ';
			if ( !Gel_IsIdentChar( before ) && !Gel_IsIdentChar( after ) )
				return true;
		}
		++i;
	}
	return false;
}

static void Gel_SkipQuotedRaw( const char *s, int n, int &i )
{
	if ( i >= n || s[i] != '"' )
		return;
	++i;
	while ( i < n && s[i] != '"' )
	{
		if ( s[i] == '\\' && i + 1 < n )
			i += 2;
		else
			++i;
	}
	if ( i < n )
		++i;
}

// Insert $detail2 and a GelCoat proxy. Patch materials return their include
// instead of being rewritten, so every team skin that includes the root picks
// the coat up. Eyes, cloak passes, and other shaders are skipped.
static int Gel_PatchVmt( const char *s, int n, CUtlBuffer &out, char *includeOut, int includeOutSize )
{
	if ( includeOut && includeOutSize > 0 )
		includeOut[0] = 0;
	if ( !s || n <= 0 )
		return GEL_PATCH_FAIL;
	if ( (unsigned char)s[0] == 0xFF || (unsigned char)s[0] == 0 )
		return GEL_PATCH_FAIL;
	if ( n >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF )
	{
		s += 3;
		n -= 3;
	}
	if ( Gel_HasToken( s, n, "$detail2" ) || Gel_HasToken( s, n, "GelCoat" ) )
		return GEL_PATCH_ALREADY;

	int shaderStart = Gel_SkipWsComments( s, n, 0 );
	int i = shaderStart;
	char shader[128];
	if ( !Gel_ReadIdent( s, n, i, shader, sizeof( shader ) ) )
		return GEL_PATCH_FAIL;
	int shaderEnd = i;
	i = Gel_SkipWsComments( s, n, i );
	if ( i >= n || s[i] != '{' )
		return GEL_PATCH_FAIL;

	int bodyOpen = i;
	int depth = 0;
	int proxiesClose = -1;
	int proxiesOpen = -1;
	int bodyClose = -1;
	char lastKey[256];
	lastKey[0] = 0;
	char include[512];
	include[0] = 0;

	while ( i < n )
	{
		if ( s[i] == '/' && i + 1 < n && s[i + 1] == '/' )
		{
			while ( i < n && s[i] != '\n' )
				++i;
			continue;
		}
		if ( s[i] == '/' && i + 1 < n && s[i + 1] == '*' )
		{
			i += 2;
			while ( i + 1 < n && !( s[i] == '*' && s[i + 1] == '/' ) )
				++i;
			if ( i + 1 < n )
				i += 2;
			else
				i = n;
			continue;
		}
		if ( s[i] == '"' )
		{
			if ( depth == 1 )
			{
				char key[256];
				if ( !Gel_ReadQuoted( s, n, i, key, sizeof( key ) ) )
					return GEL_PATCH_FAIL;
				V_strncpy( lastKey, key, sizeof( lastKey ) );
				if ( !V_stricmp( key, "include" ) )
				{
					if ( !Gel_ReadQuoted( s, n, i, include, sizeof( include ) ) )
						return GEL_PATCH_FAIL;
				}
				continue;
			}
			Gel_SkipQuotedRaw( s, n, i );
			continue;
		}
		if ( s[i] == '{' )
		{
			if ( depth == 1 && !V_stricmp( lastKey, "Proxies" ) )
				proxiesOpen = i;
			++depth;
			lastKey[0] = 0;
			++i;
			continue;
		}
		if ( s[i] == '}' )
		{
			--depth;
			if ( proxiesOpen >= 0 && proxiesClose < 0 && depth == 1 )
				proxiesClose = i;
			if ( depth == 0 )
			{
				bodyClose = i;
				break;
			}
			++i;
			continue;
		}
		if ( depth == 1 && Gel_IsIdentChar( s[i] ) )
		{
			char key[256];
			if ( !Gel_ReadIdent( s, n, i, key, sizeof( key ) ) )
				return GEL_PATCH_FAIL;
			V_strncpy( lastKey, key, sizeof( lastKey ) );
			continue;
		}
		++i;
	}

	if ( bodyClose < 0 )
		return GEL_PATCH_FAIL;

	if ( !V_stricmp( shader, "Patch" ) )
	{
		if ( !include[0] )
			return GEL_PATCH_FAIL;
		if ( includeOut && includeOutSize > 0 )
			V_strncpy( includeOut, include, includeOutSize );
		return GEL_PATCH_REDIRECT;
	}

	if ( V_stricmp( shader, "VertexLitGeneric" ) && V_stricmp( shader, "VertexLitGeneric2" ) && V_stricmp( shader, "UnlitGeneric" ) && V_stricmp( shader, "Skin" ) )
		return GEL_PATCH_SKIP;

	int extra = (int)sizeof( s_GelDetailKeys ) + (int)sizeof( s_GelProxyBlock );
	out.EnsureCapacity( out.TellPut() + n + extra + 8 );
	// Stock VertexLitGeneric is the engine DLL. The coat is VertexLitGeneric2.
	if ( !V_stricmp( shader, "VertexLitGeneric" ) )
	{
		out.Put( s, shaderStart );
		if ( shaderStart < n && s[shaderStart] == '"' )
			out.Put( "\"VertexLitGeneric2\"", 19 );
		else
			out.Put( "VertexLitGeneric2", 17 );
		out.Put( s + shaderEnd, ( bodyOpen + 1 ) - shaderEnd );
	}
	else
	{
		out.Put( s, bodyOpen + 1 );
	}
	out.Put( s_GelDetailKeys, V_strlen( s_GelDetailKeys ) );
	if ( proxiesClose >= 0 )
	{
		out.Put( s + bodyOpen + 1, proxiesClose - ( bodyOpen + 1 ) );
		out.Put( s_GelProxyInProxies, V_strlen( s_GelProxyInProxies ) );
		out.Put( s + proxiesClose, n - proxiesClose );
	}
	else
	{
		out.Put( s + bodyOpen + 1, bodyClose - ( bodyOpen + 1 ) );
		out.Put( s_GelProxyBlock, V_strlen( s_GelProxyBlock ) );
		out.Put( s + bodyClose, n - bodyClose );
	}
	return GEL_PATCH_OK;
}

static void Gel_NormalizeSlashes( char *path )
{
	V_FixSlashes( path, '/' );
	// Collapse repeated slashes so materials//foo and materials/foo match.
	char *r = path;
	char *w = path;
	char prev = 0;
	while ( *r )
	{
		if ( !( *r == '/' && prev == '/' ) )
		{
			*w++ = *r;
			prev = *r;
		}
		++r;
	}
	*w = 0;
}

static void Gel_NormalizeVmt( const char *in, const char *parentVmt, char *out, int outSize )
{
	out[0] = 0;
	if ( !in || !in[0] || outSize <= 0 )
		return;
	char tmp[1024];
	V_strncpy( tmp, in, sizeof( tmp ) );
	Gel_NormalizeSlashes( tmp );
	const char *p = tmp;
	while ( *p == '/' )
		++p;
	if ( V_strnicmp( p, "materials/", 10 ) != 0 )
	{
		if ( !V_strchr( p, '/' ) && parentVmt && parentVmt[0] )
		{
			char dir[1024];
			V_ExtractFilePath( parentVmt, dir, sizeof( dir ) );
			V_snprintf( out, outSize, "%s%s", dir, p );
		}
		else
		{
			V_snprintf( out, outSize, "materials/%s", p );
		}
	}
	else
	{
		V_strncpy( out, p, outSize );
	}
	if ( !V_stristr( out, ".vmt" ) )
		V_strncat( out, ".vmt", outSize );
	Gel_NormalizeSlashes( out );
	V_strlower( out );
}

static void Gel_NormalizeModel( const char *in, char *out, int outSize )
{
	out[0] = 0;
	if ( !in || !in[0] || outSize <= 0 )
		return;
	V_strncpy( out, in, outSize );
	Gel_NormalizeSlashes( out );
	while ( out[0] == '/' )
		V_memmove( out, out + 1, V_strlen( out ) );
	V_strlower( out );
}

static bool Gel_IsTargetClass( const char *cls )
{
	if ( !cls || !cls[0] )
		return false;
	if ( !V_strnicmp( cls, "prop_physics", 13 ) )
		return true;
	if ( !V_strnicmp( cls, "prop_ragdoll", 12 ) )
		return true;
	return false;
}

//-----------------------------------------------------------------------------
// Spreads the work across frames so launching the game doesn't hitch.
//-----------------------------------------------------------------------------
class CGelCoatUpdater : public CAutoGameSystemPerFrame, public IClientEntityListener
{
public:
	CGelCoatUpdater() : CAutoGameSystemPerFrame( "CGelCoatUpdater" )
	{
		m_bStarted = false;
		m_bListening = false;
		m_bDirsDone = false;
		m_bSchemaDone = false;
		m_bReported = false;
		m_bMapPending = false;
		m_nDirCursor = 0;
		m_nSchemaIndex = 0;
		m_nPri = 0;
		m_nBg = 0;
		m_nWritten = 0;
		m_nSkippedMod = 0;
		m_nModels = 0;
		m_nMapBaseline = 0;
		m_nSchemaWait = 0;
		m_Manifest = FILESYSTEM_INVALID_HANDLE;
	}

	virtual bool Init() { return true; }
	virtual void PostInit();
	virtual void Shutdown();
	virtual void LevelInitPostEntity();
	virtual void LevelShutdownPreEntity();
	virtual void Update( float frametime );
	virtual void OnEntityCreated( C_BaseEntity *pEnt );

	void Status() const;

private:
	void EnsureStarted();
	void LoadManifest();
	void AppendManifest( const char *mdl );
	void QueueDirs();
	void QueueItemDef( const CEconItemDefinition *pDef );
	void QueueModel( const char *mdl, bool bPriority );
	void QueueEntity( C_BaseEntity *pEnt );
	bool LooseModOverride( const char *vmtRel );
	void ProcessVmt( const char *vmtRel, const char *parentVmt, int depth );
	void ProcessModel( const char *mdl );
	void CollectModelMaterials( const char *mdl );
	bool PumpPriority();
	bool PumpDirectory();
	bool PumpSchema();
	bool PumpBackground();
	void PollPending();
	void MaybeReport();

	bool m_bStarted;
	bool m_bListening;
	bool m_bDirsDone;
	bool m_bSchemaDone;
	bool m_bReported;
	bool m_bMapPending;
	int m_nDirCursor;
	int m_nSchemaIndex;
	int m_nPri;
	int m_nBg;
	int m_nWritten;
	int m_nSkippedMod;
	int m_nModels;
	int m_nMapBaseline;
	int m_nSchemaWait;
	FileHandle_t m_Manifest;
	CUtlString m_LastDir;
	CUtlVector< CUtlString > m_Dirs;
	CUtlVector< CUtlString > m_Priority;
	CUtlVector< CUtlString > m_Background;
	CUtlVector< EHANDLE > m_Pending;
	CUtlHashtable< CUtlString, empty_t > m_QueuedModels;
	CUtlHashtable< CUtlString, empty_t > m_FinishedModels;
	CUtlHashtable< CUtlString, empty_t > m_SeenVmts;
};

static CGelCoatUpdater g_GelCoatUpdater;

void CGelCoatUpdater::Status() const
{
	Msg( "Gel coat updater: written %d, mod materials left alone %d, models %d, queued %d/%d priority %d/%d, dirs %d/%d, schema %s\n",
		m_nWritten, m_nSkippedMod, m_nModels,
		m_nBg, m_Background.Count(), m_nPri, m_Priority.Count(),
		m_nDirCursor, m_Dirs.Count(), m_bSchemaDone ? "done" : "scanning" );
}

CON_COMMAND( tf_gelcoat_updater_status, "Print gel coat material updater progress." )
{
	g_GelCoatUpdater.Status();
}

void CGelCoatUpdater::PostInit()
{
	EnsureStarted();
}

void CGelCoatUpdater::Shutdown()
{
	if ( m_bListening )
	{
		ClientEntityList().RemoveListenerEntity( this );
		m_bListening = false;
	}
	if ( m_Manifest != FILESYSTEM_INVALID_HANDLE )
	{
		g_pFullFileSystem->Close( m_Manifest );
		m_Manifest = FILESYSTEM_INVALID_HANDLE;
	}
}

void CGelCoatUpdater::EnsureStarted()
{
	if ( m_bStarted || !engine || !g_pFullFileSystem )
		return;
	m_bStarted = true;
	LoadManifest();
	QueueDirs();
	if ( !m_bListening )
	{
		ClientEntityList().AddListenerEntity( this );
		m_bListening = true;
	}
}

void CGelCoatUpdater::LoadManifest()
{
	// Scan cache only. Patched VMTs live in the mod materials folder and are committed.
	const char *rel = "gelcoat_processed.txt";
	FileHandle_t fh = g_pFullFileSystem->Open( rel, "rb", "MOD" );
	bool bGood = false;
	if ( fh )
	{
		int size = (int)g_pFullFileSystem->Size( fh );
		if ( size > 0 && size < 16 * 1024 * 1024 )
		{
			CUtlVector< char > data;
			data.SetSize( size + 1 );
			int got = g_pFullFileSystem->Read( data.Base(), size, fh );
			if ( got > 0 )
			{
				data[got] = 0;
				char *p = data.Base();
				if ( !V_strnicmp( p, "v1", 2 ) && ( p[2] == '\n' || p[2] == '\r' ) )
				{
					bGood = true;
					while ( *p && *p != '\n' )
						++p;
					if ( *p == '\n' )
						++p;
					while ( *p )
					{
						char *eol = p;
						while ( *eol && *eol != '\n' && *eol != '\r' )
							++eol;
						char saved = *eol;
						*eol = 0;
						if ( p[0] )
						{
							m_FinishedModels.Insert( p );
							m_QueuedModels.Insert( p );
						}
						*eol = saved;
						p = eol;
						if ( *p == '\r' )
							++p;
						if ( *p == '\n' )
							++p;
					}
				}
			}
		}
		g_pFullFileSystem->Close( fh );
	}

	if ( !bGood )
	{
		fh = g_pFullFileSystem->Open( rel, "wb", "MOD" );
		if ( fh )
		{
			g_pFullFileSystem->Write( "v1\n", 3, fh );
			g_pFullFileSystem->Close( fh );
		}
	}
	m_Manifest = g_pFullFileSystem->Open( rel, "ab", "MOD" );
}

void CGelCoatUpdater::AppendManifest( const char *mdl )
{
	if ( m_Manifest == FILESYSTEM_INVALID_HANDLE || !mdl || !mdl[0] )
		return;
	char line[1024];
	V_snprintf( line, sizeof( line ), "%s\n", mdl );
	g_pFullFileSystem->Write( line, V_strlen( line ), m_Manifest );
	g_pFullFileSystem->Flush( m_Manifest );
}

void CGelCoatUpdater::QueueDirs()
{
	// Weapons, then cosmetics. Physics props are queued from the loaded map.
	static const char *s_dirs[] =
	{
		"models/props_halloween",
		"models/weapons",
		"models/player",
		"models/workshop",
	};
	for ( int i = 0; i < ARRAYSIZE( s_dirs ); ++i )
		m_Dirs.AddToTail( s_dirs[i] );
}

void CGelCoatUpdater::QueueItemDef( const CEconItemDefinition *pDef )
{
	if ( !pDef )
		return;
	QueueModel( pDef->GetBasePlayerDisplayModel(), false );
	QueueModel( pDef->GetWorldDisplayModel(), false );
	QueueModel( pDef->GetExtraWearableModel(), false );
	QueueModel( pDef->GetExtraWearableViewModel(), false );
	QueueModel( pDef->GetVisionFilteredDisplayModel(), false );

	for ( int team = 0; team < TEAM_VISUAL_SECTIONS; ++team )
	{
		perteamvisuals_t *pVis = pDef->GetPerTeamVisual( team );
		if ( !pVis )
			continue;
		for ( int m = 0; m < pVis->m_AttachedModels.Count(); ++m )
			QueueModel( pVis->m_AttachedModels[m].m_pszModelName, false );
		for ( int m = 0; m < pVis->m_AttachedModelsFestive.Count(); ++m )
			QueueModel( pVis->m_AttachedModelsFestive[m].m_pszModelName, false );
		for ( int s = 0; s < pVis->m_Styles.Count(); ++s )
		{
			const CEconStyleInfo *pStyle = pVis->m_Styles[s];
			if ( pStyle )
				QueueModel( pStyle->GetBasePlayerDisplayModel(), false );
		}
	}
}

void CGelCoatUpdater::QueueModel( const char *mdl, bool bPriority )
{
	if ( !mdl || !mdl[0] || mdl[0] == '*' )
		return;
	char norm[1024];
	Gel_NormalizeModel( mdl, norm, sizeof( norm ) );
	const char *ext = V_GetFileExtension( norm );
	if ( !ext || V_stricmp( ext, "mdl" ) )
		return;
	if ( m_FinishedModels.HasElement( norm ) )
		return;
	if ( !m_QueuedModels.HasElement( norm ) )
	{
		m_QueuedModels.Insert( norm );
		m_Background.AddToTail( norm );
	}
	if ( bPriority )
		m_Priority.AddToTail( norm );
}

void CGelCoatUpdater::QueueEntity( C_BaseEntity *pEnt )
{
	if ( !pEnt || !modelinfo )
		return;
	const char *cls = pEnt->GetClassname();
	if ( !Gel_IsTargetClass( cls ) )
		return;
	const model_t *pModel = pEnt->GetModel();
	if ( !pModel )
	{
		m_Pending.AddToTail( pEnt );
		return;
	}
	const char *mdl = modelinfo->GetModelName( pModel );
	if ( mdl && mdl[0] && mdl[0] != '*' )
		QueueModel( mdl, true );
}

void CGelCoatUpdater::OnEntityCreated( C_BaseEntity *pEnt )
{
	if ( !tf_gelcoat_updater.GetBool() )
		return;
	QueueEntity( pEnt );
}

void CGelCoatUpdater::LevelInitPostEntity()
{
	if ( !tf_gelcoat_updater.GetBool() )
		return;
	EnsureStarted();
	m_bMapPending = true;
	m_nMapBaseline = m_nWritten;

	C_BaseEntityIterator it;
	for ( C_BaseEntity *pEnt = it.Next(); pEnt; pEnt = it.Next() )
		QueueEntity( pEnt );

	// Physics props should be patched before the next frame.
	float start = Plat_FloatTime();
	while ( PumpPriority() && ( Plat_FloatTime() - start ) < 0.25f )
		;
}

void CGelCoatUpdater::LevelShutdownPreEntity()
{
	m_Pending.RemoveAll();
}

bool CGelCoatUpdater::LooseModOverride( const char *vmtRel )
{
	// Absolute check for the mod materials folder itself.
	char absPath[1024];
	V_snprintf( absPath, sizeof( absPath ), "%s/%s", engine->GetGameDirectory(), vmtRel );
	V_FixSlashes( absPath );
	FileHandle_t abs = g_pFullFileSystem->Open( absPath, "rb" );
	if ( abs )
	{
		g_pFullFileSystem->Close( abs );
		return true;
	}

	char resolved[1024];
	if ( !g_pFullFileSystem->RelativePathToFullPath( vmtRel, "GAME", resolved, sizeof( resolved ), FILTER_CULLPACK, NULL ) )
		return false;
	V_FixSlashes( resolved, '/' );
	char gameDir[MAX_PATH];
	V_strncpy( gameDir, engine->GetGameDirectory(), sizeof( gameDir ) );
	V_FixSlashes( gameDir, '/' );
	int n = V_strlen( gameDir );
	while ( n > 0 && gameDir[n - 1] == '/' )
		gameDir[--n] = 0;
	if ( n <= 0 || V_strnicmp( resolved, gameDir, n ) != 0 )
		return false;
	return resolved[n] == '/';
}

void CGelCoatUpdater::ProcessVmt( const char *vmtRel, const char *parentVmt, int depth )
{
	char rel[1024];
	Gel_NormalizeVmt( vmtRel, parentVmt, rel, sizeof( rel ) );
	if ( !rel[0] || depth > 8 )
		return;
	if ( m_SeenVmts.HasElement( rel ) )
		return;
	m_SeenVmts.Insert( rel );

	// Already shipped in the mod (or a loose override under the game directory). Don't rewrite it.
	if ( LooseModOverride( rel ) )
	{
		++m_nSkippedMod;
		return;
	}

	PathTypeQuery_t pathType = PATH_IS_NORMAL;
	char resolved[1024];
	if ( g_pFullFileSystem->RelativePathToFullPath( rel, "GAME", resolved, sizeof( resolved ), FILTER_NONE, &pathType ) )
	{
		if ( pathType & PATH_IS_MAPPACKFILE )
			return;
	}

	FileHandle_t fh = g_pFullFileSystem->Open( rel, "rb", "GAME" );
	if ( !fh )
		return;
	int size = (int)g_pFullFileSystem->Size( fh );
	if ( size <= 0 || size > 512 * 1024 )
	{
		g_pFullFileSystem->Close( fh );
		return;
	}
	CUtlVector< char > text;
	text.SetSize( size + 1 );
	int got = g_pFullFileSystem->Read( text.Base(), size, fh );
	g_pFullFileSystem->Close( fh );
	if ( got <= 0 )
		return;
	text[got] = 0;

	CUtlBuffer patched( 0, got + 512, 0 );
	char include[512];
	int result = Gel_PatchVmt( text.Base(), got, patched, include, sizeof( include ) );
	if ( result == GEL_PATCH_REDIRECT )
	{
		ProcessVmt( include, rel, depth + 1 );
		return;
	}
	if ( result != GEL_PATCH_OK )
		return;

	char dir[1024];
	V_ExtractFilePath( rel, dir, sizeof( dir ) );
	if ( V_strcmp( m_LastDir.Get(), dir ) != 0 )
	{
		g_pFullFileSystem->CreateDirHierarchy( dir, "MOD" );
		m_LastDir = dir;
	}
	FileHandle_t out = g_pFullFileSystem->Open( rel, "wb", "MOD" );
	if ( !out )
		return;
	g_pFullFileSystem->Write( patched.Base(), patched.TellPut(), out );
	g_pFullFileSystem->Close( out );
	++m_nWritten;

	if ( materials )
	{
		const char *matName = rel;
		if ( !V_strnicmp( matName, "materials/", 10 ) )
			matName += 10;
		char lookup[1024];
		V_strncpy( lookup, matName, sizeof( lookup ) );
		char *dot = V_stristr( lookup, ".vmt" );
		if ( dot )
			*dot = 0;
		if ( materials->IsMaterialLoaded( lookup ) )
		{
			IMaterial *pMat = materials->FindMaterial( lookup, TEXTURE_GROUP_MODEL, false );
			if ( !IsErrorMaterial( pMat ) )
				pMat->Refresh();
		}
	}
}

static bool Gel_EnsureMdl( FileHandle_t fh, CUtlVector< unsigned char > &data, int fileSize, int need )
{
	if ( need < 0 || need > fileSize || need > 1024 * 1024 )
		return false;
	if ( need <= data.Count() )
		return true;
	int old = data.Count();
	data.SetSize( need );
	g_pFullFileSystem->Seek( fh, old, FILESYSTEM_SEEK_HEAD );
	int got = g_pFullFileSystem->Read( data.Base() + old, need - old, fh );
	return got == ( need - old );
}

static bool Gel_CString( const unsigned char *base, int size, int offset, char *out, int outSize )
{
	if ( offset < 0 || offset >= size || outSize <= 0 )
		return false;
	int o = 0;
	while ( offset < size && base[offset] && o < outSize - 1 )
		out[o++] = (char)base[offset++];
	out[o] = 0;
	return o > 0 && offset < size;
}

void CGelCoatUpdater::CollectModelMaterials( const char *mdl )
{
	FileHandle_t fh = g_pFullFileSystem->Open( mdl, "rb", "GAME" );
	if ( !fh )
		return;
	int fileSize = (int)g_pFullFileSystem->Size( fh );
	if ( fileSize < (int)sizeof( studiohdr_t ) || fileSize > 256 * 1024 * 1024 )
	{
		g_pFullFileSystem->Close( fh );
		return;
	}
	CUtlVector< unsigned char > data;
	int initial = MIN( fileSize, 64 * 1024 );
	data.SetSize( initial );
	g_pFullFileSystem->Read( data.Base(), initial, fh );
	if ( !Gel_EnsureMdl( fh, data, fileSize, sizeof( studiohdr_t ) ) )
	{
		g_pFullFileSystem->Close( fh );
		return;
	}
	if ( data[0] != 'I' || data[1] != 'D' || data[2] != 'S' || data[3] != 'T' )
	{
		g_pFullFileSystem->Close( fh );
		return;
	}
	studiohdr_t *pHdr = (studiohdr_t *)data.Base();
	if ( pHdr->version < 44 || pHdr->version > 60 )
	{
		g_pFullFileSystem->Close( fh );
		return;
	}
	int numTextures = pHdr->numtextures;
	int numCd = pHdr->numcdtextures;
	int numInc = pHdr->numincludemodels;
	if ( numTextures < 0 || numTextures > 128 || numCd < 0 || numCd > 32 || numInc < 0 || numInc > 32 )
	{
		g_pFullFileSystem->Close( fh );
		return;
	}
	int need = (int)sizeof( studiohdr_t );
	if ( numTextures > 0 )
		need = MAX( need, pHdr->textureindex + numTextures * (int)sizeof( mstudiotexture_t ) );
	if ( numCd > 0 )
		need = MAX( need, pHdr->cdtextureindex + numCd * (int)sizeof( int ) );
	if ( numInc > 0 )
		need = MAX( need, pHdr->includemodelindex + numInc * (int)sizeof( mstudiomodelgroup_t ) );
	if ( !Gel_EnsureMdl( fh, data, fileSize, need + 4 ) )
	{
		g_pFullFileSystem->Close( fh );
		return;
	}
	pHdr = (studiohdr_t *)data.Base();

	int nameNeed = data.Count();
	if ( numTextures > 0 )
	{
		for ( int i = 0; i < numTextures; ++i )
		{
			mstudiotexture_t *pTex = pHdr->pTexture( i );
			int absOff = (int)( (unsigned char *)pTex - data.Base() ) + pTex->sznameindex;
			nameNeed = MAX( nameNeed, absOff + 160 );
		}
	}
	if ( numCd > 0 )
	{
		for ( int i = 0; i < numCd; ++i )
		{
			int *pOff = (int *)( (unsigned char *)pHdr + pHdr->cdtextureindex ) + i;
			if ( (unsigned char *)pOff + sizeof( int ) <= data.Base() + data.Count() )
				nameNeed = MAX( nameNeed, *pOff + 160 );
		}
	}
	if ( numInc > 0 )
	{
		for ( int i = 0; i < numInc; ++i )
		{
			mstudiomodelgroup_t *pGroup = pHdr->pModelGroup( i );
			int absOff = (int)( (unsigned char *)pGroup - data.Base() ) + pGroup->sznameindex;
			nameNeed = MAX( nameNeed, absOff + 160 );
		}
	}
	if ( !Gel_EnsureMdl( fh, data, fileSize, nameNeed ) )
	{
		// Keep whatever we managed to read.
	}
	g_pFullFileSystem->Close( fh );
	pHdr = (studiohdr_t *)data.Base();
	int dataSize = data.Count();

	char cd[8][256];
	int nCd = 0;
	if ( numCd <= 0 )
	{
		cd[0][0] = 0;
		nCd = 1;
	}
	else
	{
		for ( int i = 0; i < numCd && nCd < 8; ++i )
		{
			int *pOff = (int *)( (unsigned char *)pHdr + pHdr->cdtextureindex ) + i;
			if ( (unsigned char *)( pOff + 1 ) > data.Base() + dataSize )
				continue;
			cd[nCd][0] = 0;
			Gel_CString( data.Base(), dataSize, *pOff, cd[nCd], sizeof( cd[0] ) );
			++nCd;
		}
		if ( nCd == 0 )
		{
			cd[0][0] = 0;
			nCd = 1;
		}
	}

	for ( int t = 0; t < numTextures; ++t )
	{
		mstudiotexture_t *pTex = pHdr->pTexture( t );
		int absOff = (int)( (unsigned char *)pTex - data.Base() ) + pTex->sznameindex;
		char texName[256];
		if ( !Gel_CString( data.Base(), dataSize, absOff, texName, sizeof( texName ) ) )
			continue;
		char chosen[1024];
		chosen[0] = 0;
		for ( int c = 0; c < nCd; ++c )
		{
			char path[1024];
			V_snprintf( path, sizeof( path ), "materials/%s%s.vmt", cd[c], texName );
			Gel_NormalizeSlashes( path );
			V_strlower( path );
			if ( g_pFullFileSystem->FileExists( path, "GAME" ) )
			{
				V_strncpy( chosen, path, sizeof( chosen ) );
				break;
			}
			if ( !chosen[0] )
				V_strncpy( chosen, path, sizeof( chosen ) );
		}
		if ( chosen[0] )
			ProcessVmt( chosen, NULL, 0 );
	}

	for ( int i = 0; i < numInc; ++i )
	{
		mstudiomodelgroup_t *pGroup = pHdr->pModelGroup( i );
		int absOff = (int)( (unsigned char *)pGroup - data.Base() ) + pGroup->sznameindex;
		char inc[1024];
		if ( !Gel_CString( data.Base(), dataSize, absOff, inc, sizeof( inc ) ) )
			continue;
		if ( !V_stristr( inc, ".mdl" ) )
			continue;
		if ( !V_strchr( inc, '/' ) && !V_strchr( inc, '\\' ) )
		{
			char dir[1024];
			char joined[1024];
			V_ExtractFilePath( mdl, dir, sizeof( dir ) );
			V_snprintf( joined, sizeof( joined ), "%s%s", dir, inc );
			QueueModel( joined, false );
		}
		else
		{
			QueueModel( inc, false );
		}
	}
}

void CGelCoatUpdater::ProcessModel( const char *mdl )
{
	if ( !mdl || !mdl[0] )
		return;
	if ( m_FinishedModels.HasElement( mdl ) )
		return;
	CollectModelMaterials( mdl );
	m_FinishedModels.Insert( mdl );
	AppendManifest( mdl );
	++m_nModels;
}

bool CGelCoatUpdater::PumpPriority()
{
	if ( m_nPri >= m_Priority.Count() )
		return false;
	char mdl[1024];
	V_strncpy( mdl, m_Priority[m_nPri].Get(), sizeof( mdl ) );
	++m_nPri;
	ProcessModel( mdl );
	return true;
}

bool CGelCoatUpdater::PumpDirectory()
{
	if ( m_nDirCursor >= m_Dirs.Count() )
	{
		m_bDirsDone = true;
		return false;
	}
	char dir[1024];
	V_strncpy( dir, m_Dirs[m_nDirCursor].Get(), sizeof( dir ) );
	++m_nDirCursor;
	char wild[1024];
	V_snprintf( wild, sizeof( wild ), "%s/*", dir );
	FileFindHandle_t find;
	const char *name = g_pFullFileSystem->FindFirstEx( wild, "GAME", &find );
	if ( !name )
		return true;
	while ( name )
	{
		if ( name[0] != '.' )
		{
			char child[1024];
			V_snprintf( child, sizeof( child ), "%s/%s", dir, name );
			if ( g_pFullFileSystem->FindIsDirectory( find ) )
			{
				m_Dirs.AddToTail( child );
			}
			else
			{
				const char *ext = V_GetFileExtension( name );
				if ( ext && !V_stricmp( ext, "mdl" ) )
					QueueModel( child, false );
			}
		}
		name = g_pFullFileSystem->FindNext( find );
	}
	g_pFullFileSystem->FindClose( find );
	return true;
}

bool CGelCoatUpdater::PumpSchema()
{
	if ( m_bSchemaDone )
		return false;
	GameItemSchema_t *pSchema = GetItemSchema();
	if ( !pSchema || pSchema->GetItemDefinitionMap().Count() <= 0 )
	{
		// Schema init runs before PostInit, but don't give up if it isn't populated yet.
		if ( ++m_nSchemaWait < 600 )
			return false;
		m_bSchemaDone = true;
		return false;
	}
	const CEconItemSchema::ItemDefinitionMap_t &map = pSchema->GetItemDefinitionMap();
	int maxI = map.MaxElement();
	int seen = 0;
	int i = m_nSchemaIndex;
	for ( ; i < maxI && seen < 250; ++i )
	{
		if ( !map.IsValidIndex( i ) )
			continue;
		++seen;
		QueueItemDef( map[i] );
	}
	m_nSchemaIndex = i;
	if ( i >= maxI )
		m_bSchemaDone = true;
	return seen > 0;
}

bool CGelCoatUpdater::PumpBackground()
{
	if ( m_nBg >= m_Background.Count() )
		return false;
	char mdl[1024];
	V_strncpy( mdl, m_Background[m_nBg].Get(), sizeof( mdl ) );
	++m_nBg;
	ProcessModel( mdl );
	return true;
}

void CGelCoatUpdater::PollPending()
{
	for ( int i = m_Pending.Count() - 1; i >= 0; --i )
	{
		C_BaseEntity *pEnt = m_Pending[i].Get();
		if ( !pEnt )
		{
			m_Pending.FastRemove( i );
			continue;
		}
		const char *cls = pEnt->GetClassname();
		if ( !cls || !cls[0] )
			continue;
		if ( !Gel_IsTargetClass( cls ) )
		{
			m_Pending.FastRemove( i );
			continue;
		}
		if ( !modelinfo || !pEnt->GetModel() )
			continue;
		const char *mdl = modelinfo->GetModelName( pEnt->GetModel() );
		if ( mdl && mdl[0] && mdl[0] != '*' )
			QueueModel( mdl, true );
		m_Pending.FastRemove( i );
	}
}

void CGelCoatUpdater::MaybeReport()
{
	if ( m_bMapPending && m_nPri >= m_Priority.Count() )
	{
		m_bMapPending = false;
		int wrote = m_nWritten - m_nMapBaseline;
		if ( wrote > 0 )
			Msg( "Gel coat updater: wrote %d material overrides for this map.\n", wrote );
	}
	if ( m_bReported || !m_bDirsDone || !m_bSchemaDone )
		return;
	if ( m_nPri < m_Priority.Count() || m_nBg < m_Background.Count() )
		return;
	m_bReported = true;
	if ( m_nWritten == 0 && m_nSkippedMod == 0 )
	{
		Msg( "Gel coat updater: materials already prepared (%d models).\n", m_FinishedModels.Count() );
	}
	else
	{
		Msg( "Gel coat updater: wrote %d material overrides, left %d mod materials alone (%d models).\n",
			m_nWritten, m_nSkippedMod, m_nModels );
	}
}

void CGelCoatUpdater::Update( float frametime )
{
	if ( !tf_gelcoat_updater.GetBool() )
		return;
	EnsureStarted();
	if ( !m_bStarted )
		return;
	PollPending();

	float start = Plat_FloatTime();
	const float budget = 0.006f;
	int guard = 0;
	while ( ( Plat_FloatTime() - start ) < budget && guard < 48 )
	{
		++guard;
		if ( PumpPriority() )
			continue;
		if ( PumpDirectory() )
			continue;
		if ( PumpSchema() )
			continue;
		if ( PumpBackground() )
			continue;
		break;
	}
	MaybeReport();
}
