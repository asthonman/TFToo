//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Listen-server dialog that does not rebuild or leak a map list.
//
// Not a standalone vpc $File. client_win64_tf.vcxproj is generated and
// stores a CRC of client_tf.vpc; adding a $File makes that check fail
// until VPC is regenerated. tf_matchmaking_dashboard.cpp includes this
// file so it builds as part of a translation unit already in the project.
//
//=============================================================================//

#include "cbase.h"
#include "tf_hostserver_dialog.h"
#include "ienginevgui.h"
#include "vgui/IVGui.h"
#include "vgui/IInput.h"
#include "vgui_controls/ListPanel.h"
#include "vgui_controls/TextEntry.h"
#include "vgui_controls/Button.h"
#include "vgui_controls/Label.h"
#include "tier1/convar.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

using namespace vgui;

static CTFHostServerDialog *s_pHostServerDialog = NULL;

static const float kHostMapSliceSeconds = 0.002f;

//-----------------------------------------------------------------------------
// Map names go into a console command. Reject anything that could break out of it.
//-----------------------------------------------------------------------------
static bool IsHostableMapName( const char *psz )
{
	if ( !psz || !psz[0] )
		return false;

	int nLen = V_strlen( psz );
	if ( nLen > 128 )
		return false;
	if ( V_strstr( psz, ".." ) )
		return false;
	if ( psz[0] == '/' || psz[nLen - 1] == '/' )
		return false;

	for ( int i = 0; i < nLen; ++i )
	{
		char c = psz[i];
		bool bOk = ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' )
			|| c == '_' || c == '-' || c == '/' || c == '.';
		if ( !bOk )
			return false;
	}

	return true;
}

static void CopyCommandToken( char *pszOut, int nOut, const char *pszIn )
{
	int o = 0;
	if ( !pszIn )
		pszIn = "";

	for ( int i = 0; pszIn[i] && o < nOut - 1; ++i )
	{
		char c = pszIn[i];
		if ( c == '"' || c == '\n' || c == '\r' || c == ';' || c == '%' || c == '\\' )
			continue;
		pszOut[o++] = c;
	}
	pszOut[o] = 0;
}

static int HostedMaxPlayerCap()
{
	// Same cap GetPlayerLimits advertises to the create-server dialog.
#ifdef PLATFORM_64BITS
	return MAX_PLAYERS;
#else
	return 33;
#endif
}

static int __cdecl HostServerMapSort( const CUtlString *pA, const CUtlString *pB )
{
	return V_stricmp( pA->Get(), pB->Get() );
}

//-----------------------------------------------------------------------------
CTFHostServerDialog::CTFHostServerDialog( vgui::Panel *parent ) : BaseClass( parent, "TFHostServerDialog" )
{
	m_hFind = FILESYSTEM_INVALID_FIND_HANDLE;
	m_pszFind = NULL;
	m_eState = k_eMapsIdle;
	m_nFillIndex = 0;
	m_bUserPicked = false;
	m_bApplyingSelection = false;

	DisableFadeEffect();
	SetDeleteSelfOnClose( false );
	SetSizeable( false );
	SetProportional( false );
	SetMinimumSize( 440, 520 );
	SetSize( 440, 520 );
	SetTitle( "#GameUI_CreateServer", true );

	m_pMapList = new ListPanel( this, "MapList" );
	m_pMapList->SetMultiselectEnabled( false );
	m_pMapList->AddColumnHeader( 0, "map", "Map", 400 );
	m_pMapList->SetColumnSortable( 0, true );
	m_pMapList->SetEmptyListText( "Finding maps..." );
	m_pMapList->AddActionSignalTarget( this );

	m_pHostnameLabel = new Label( this, "HostnameLabel", "Server name" );
	m_pHostname = new TextEntry( this, "Hostname" );
	m_pPasswordLabel = new Label( this, "PasswordLabel", "Password" );
	m_pPassword = new TextEntry( this, "Password" );
	m_pMaxPlayersLabel = new Label( this, "MaxPlayersLabel", "Max players" );
	m_pMaxPlayers = new TextEntry( this, "MaxPlayers" );
	m_pMaxPlayers->SetText( "32" );

	ConVarRef hostname( "hostname" );
	if ( hostname.IsValid() && hostname.GetString()[0] )
		m_pHostname->SetText( hostname.GetString() );
	else
		m_pHostname->SetText( "Team Fortress Too" );

	ConVarRef password( "sv_password" );
	if ( password.IsValid() )
		m_pPassword->SetText( password.GetString() );

	m_pStartButton = new Button( this, "StartButton", "Start" );
	m_pStartButton->SetCommand( "StartServer" );
	m_pStartButton->SetEnabled( false );
	m_pCancelButton = new Button( this, "CancelButton", "Cancel" );
	m_pCancelButton->SetCommand( "Close" );

	KeyValues *pSaved = new KeyValues( "ServerConfig" );
	if ( pSaved->LoadFromFile( filesystem, "ServerConfig.vdf", "MOD" ) || pSaved->LoadFromFile( filesystem, "ServerConfig.vdf", "GAME" ) )
	{
		m_sSavedMap = pSaved->GetString( "map", "" );
	}
	pSaved->deleteThis();

	vgui::ivgui()->AddTickSignal( GetVPanel() );
}

CTFHostServerDialog::~CTFHostServerDialog()
{
	if ( m_hFind != FILESYSTEM_INVALID_FIND_HANDLE )
	{
		filesystem->FindClose( m_hFind );
		m_hFind = FILESYSTEM_INVALID_FIND_HANDLE;
	}
	vgui::ivgui()->RemoveTickSignal( GetVPanel() );
	if ( s_pHostServerDialog == this )
		s_pHostServerDialog = NULL;
}

void CTFHostServerDialog::PerformLayout()
{
	BaseClass::PerformLayout();

	int wide, tall;
	GetSize( wide, tall );

	int x = 10;
	int y = 32;
	int inner = wide - 20;
	int listTall = tall - 156;
	if ( listTall < 80 )
		listTall = 80;

	m_pMapList->SetBounds( x, y, inner, listTall );
	y += listTall + 8;

	m_pHostnameLabel->SetBounds( x, y, 90, 20 );
	m_pHostname->SetBounds( x + 94, y, inner - 94, 22 );
	y += 28;

	m_pPasswordLabel->SetBounds( x, y, 90, 20 );
	m_pPassword->SetBounds( x + 94, y, 120, 22 );
	m_pMaxPlayersLabel->SetBounds( x + 224, y, 80, 20 );
	m_pMaxPlayers->SetBounds( x + 308, y, inner - 308, 22 );
	y += 34;

	m_pStartButton->SetBounds( x, y, 120, 28 );
	m_pCancelButton->SetBounds( x + 128, y, 120, 28 );
}

void CTFHostServerDialog::BeginScan()
{
	m_pszFind = filesystem->FindFirstEx( "maps/*.bsp", "GAME", &m_hFind );
	m_eState = k_eMapsScan;
	if ( !m_pszFind )
	{
		if ( m_hFind != FILESYSTEM_INVALID_FIND_HANDLE )
		{
			filesystem->FindClose( m_hFind );
			m_hFind = FILESYSTEM_INVALID_FIND_HANDLE;
		}
		m_pMapList->SetEmptyListText( "No maps found" );
		m_eState = k_eMapsDone;
		vgui::ivgui()->RemoveTickSignal( GetVPanel() );
	}
}

void CTFHostServerDialog::AddMapName( const char *pszFilename )
{
	if ( !pszFilename || !pszFilename[0] )
		return;

	char szMap[256];
	V_StripExtension( pszFilename, szMap, sizeof( szMap ) );
	V_FixSlashes( szMap, '/' );

	const char *pszMap = szMap;
	if ( !V_strnicmp( pszMap, "maps/", 5 ) )
		pszMap += 5;

	if ( !IsHostableMapName( pszMap ) )
		return;
	if ( !V_stricmp( pszMap, "test_speakers" ) || !V_stricmp( pszMap, "test_hardware" ) )
		return;

	m_vecMaps.AddToTail( pszMap );
}

void CTFHostServerDialog::UniqueMaps()
{
	int nWrite = 0;
	for ( int i = 0; i < m_vecMaps.Count(); ++i )
	{
		if ( nWrite > 0 && !V_stricmp( m_vecMaps[nWrite - 1].Get(), m_vecMaps[i].Get() ) )
			continue;
		if ( nWrite != i )
			m_vecMaps[nWrite] = m_vecMaps[i];
		++nWrite;
	}
	if ( nWrite < m_vecMaps.Count() )
		m_vecMaps.RemoveMultipleFromTail( m_vecMaps.Count() - nWrite );
}

void CTFHostServerDialog::AddMapRow( int nIndex )
{
	KeyValues *pRow = new KeyValues( "map" );
	pRow->SetString( "map", m_vecMaps[nIndex].Get() );
	// ListPanel copies the KeyValues. The original has to be freed here or it leaks.
	m_pMapList->AddItem( pRow, 0, false, false );
	pRow->deleteThis();
}

void CTFHostServerDialog::FinishFill()
{
	if ( m_pMapList->GetItemCount() <= 0 )
	{
		m_pMapList->SetEmptyListText( "No maps found" );
		UpdateStartEnabled();
		return;
	}

	if ( !m_bUserPicked )
	{
		int nSelect = m_pMapList->GetItemIDFromRow( 0 );
		if ( m_sSavedMap.Length() > 0 )
		{
			for ( int i = 0; i < m_pMapList->GetItemCount(); ++i )
			{
				int nItem = m_pMapList->GetItemIDFromRow( i );
				KeyValues *pRow = m_pMapList->GetItem( nItem );
				if ( pRow && !V_stricmp( pRow->GetString( "map" ), m_sSavedMap.Get() ) )
				{
					nSelect = nItem;
					break;
				}
			}
		}

		m_bApplyingSelection = true;
		m_pMapList->SetSingleSelectedItem( nSelect );
		m_bApplyingSelection = false;
	}

	UpdateStartEnabled();
}

void CTFHostServerDialog::UpdateStartEnabled()
{
	m_pStartButton->SetEnabled( m_pMapList->GetSelectedItemsCount() > 0 );
}

void CTFHostServerDialog::OnTick()
{
	if ( m_eState == k_eMapsDone )
		return;

	if ( m_eState == k_eMapsIdle )
	{
		BeginScan();
		if ( m_eState != k_eMapsScan )
			return;
	}

	const float flDeadline = Plat_FloatTime() + kHostMapSliceSeconds;

	if ( m_eState == k_eMapsScan )
	{
		while ( m_pszFind && Plat_FloatTime() < flDeadline )
		{
			AddMapName( m_pszFind );
			m_pszFind = filesystem->FindNext( m_hFind );
		}

		if ( !m_pszFind )
		{
			filesystem->FindClose( m_hFind );
			m_hFind = FILESYSTEM_INVALID_FIND_HANDLE;
			m_vecMaps.Sort( HostServerMapSort );
			UniqueMaps();
			m_nFillIndex = 0;
			m_eState = k_eMapsFill;
			if ( m_vecMaps.Count() <= 0 )
			{
				m_pMapList->SetEmptyListText( "No maps found" );
				m_eState = k_eMapsDone;
				vgui::ivgui()->RemoveTickSignal( GetVPanel() );
			}
		}
		return;
	}

	if ( m_eState == k_eMapsFill )
	{
		while ( m_nFillIndex < m_vecMaps.Count() && Plat_FloatTime() < flDeadline )
		{
			AddMapRow( m_nFillIndex );
			++m_nFillIndex;
		}

		if ( m_nFillIndex >= m_vecMaps.Count() )
		{
			FinishFill();
			m_eState = k_eMapsDone;
			vgui::ivgui()->RemoveTickSignal( GetVPanel() );
		}
	}
}

void CTFHostServerDialog::OnItemSelected( int itemID )
{
	if ( itemID < 0 )
	{
		UpdateStartEnabled();
		return;
	}

	if ( !m_bApplyingSelection )
		m_bUserPicked = true;
	UpdateStartEnabled();
}

void CTFHostServerDialog::StartServer()
{
	if ( m_pMapList->GetSelectedItemsCount() <= 0 )
		return;

	int nItem = m_pMapList->GetSelectedItem( 0 );
	KeyValues *pRow = m_pMapList->GetItem( nItem );
	if ( !pRow )
		return;

	const char *pszMap = pRow->GetString( "map", "" );
	if ( !IsHostableMapName( pszMap ) )
		return;

	char szHost[128];
	char szPassword[128];
	char szPlayers[16];
	m_pHostname->GetText( szHost, sizeof( szHost ) );
	m_pPassword->GetText( szPassword, sizeof( szPassword ) );
	m_pMaxPlayers->GetText( szPlayers, sizeof( szPlayers ) );

	char szHostSafe[128];
	char szPasswordSafe[128];
	CopyCommandToken( szHostSafe, sizeof( szHostSafe ), szHost );
	CopyCommandToken( szPasswordSafe, sizeof( szPasswordSafe ), szPassword );
	if ( !szHostSafe[0] )
		V_strncpy( szHostSafe, "Team Fortress Too", sizeof( szHostSafe ) );

	int nPlayers = 32;
	if ( szPlayers[0] )
		nPlayers = atoi( szPlayers );
	if ( nPlayers < 2 )
		nPlayers = 2;
	int nCap = HostedMaxPlayerCap();
	if ( nPlayers > nCap )
		nPlayers = nCap;

	KeyValues *pSaved = new KeyValues( "ServerConfig" );
	pSaved->LoadFromFile( filesystem, "ServerConfig.vdf", "MOD" );
	pSaved->SetString( "map", pszMap );
	pSaved->SaveToFile( filesystem, "ServerConfig.vdf", "MOD" );
	pSaved->deleteThis();

	// Same as the GameUI create-server dialog: don't carry demo/cheat cvars into the listen server.
	g_pCVar->RevertFlaggedConVars( FCVAR_REPLICATED );
	g_pCVar->RevertFlaggedConVars( FCVAR_CHEAT );

	char szCommand[512];
	V_snprintf( szCommand, sizeof( szCommand ),
		"disconnect\nwait\nwait\nsv_lan 1\nsetmaster enable\nmaxplayers %d\nsv_password \"%s\"\nhostname \"%s\"\nprogress_enable\nmap %s\n",
		nPlayers, szPasswordSafe, szHostSafe, pszMap );

	engine->ClientCmd_Unrestricted( szCommand );
	OnCommand( "Close" );
}

void CTFHostServerDialog::OnCommand( const char *command )
{
	if ( !V_stricmp( command, "StartServer" ) )
	{
		StartServer();
		return;
	}

	BaseClass::OnCommand( command );
}

void CTFHostServerDialog::OnKeyCodeTyped( vgui::KeyCode code )
{
	if ( code == KEY_ESCAPE )
	{
		OnCommand( "Close" );
		return;
	}

	if ( code == KEY_ENTER || code == KEY_PAD_ENTER )
	{
		OnCommand( "StartServer" );
		return;
	}

	BaseClass::OnKeyCodeTyped( code );
}

void OpenTFHostServerDialog()
{
	if ( !s_pHostServerDialog )
	{
		s_pHostServerDialog = new CTFHostServerDialog( NULL );
		s_pHostServerDialog->SetParent( enginevgui->GetPanel( PANEL_GAMEUIDLL ) );
	}

	// DoModal while we are already the modal surface stores ourselves as the
	// previous modal, so the next close restores a dead modal lock.
	if ( !s_pHostServerDialog->IsVisible() )
		s_pHostServerDialog->DoModal();
	else
		s_pHostServerDialog->Activate();
}
