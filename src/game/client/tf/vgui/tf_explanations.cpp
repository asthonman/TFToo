//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Global explanation popups and the text tooltips those panels share.
//
//=============================================================================//

#include "cbase.h"
#include "ienginevgui.h"
#include "tf_explanations.h"
#include "clientmode_tf.h"
#include "filesystem.h"
#include "econ_controls.h"
#include "tf_controls.h"
#include "tf_hud_mainmenuoverride.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

using namespace vgui;

void ParentAboveUI( vgui::Panel *pChild )
{
	if ( !pChild )
		return;

	vgui::Panel *pParent = NULL;
	if ( gViewPortInterface )
	{
		pParent = (CHudMainMenuOverride*)gViewPortInterface->FindPanelByName( PANEL_MAINMENUOVERRIDE );
	}
	if ( !pParent && g_pClientMode )
	{
		pParent = g_pClientMode->GetViewport();
	}
	if ( !pParent )
		return;

	bool bKeyboard = pChild->IsKeyBoardInputEnabled();
	bool bMouse = pChild->IsMouseInputEnabled();
	pChild->SetAutoDelete( false );
	pChild->SetParent( pParent );
	pChild->SetKeyBoardInputEnabled( bKeyboard );
	pChild->SetMouseInputEnabled( bMouse );
	pChild->SetProportional( true );
	pChild->MoveToFront();
}

CExplanationPopup* ShowDashboardExplanation( const char* pszExplanation )
{
	static CExplanationManager *s_pManager = NULL;
	if ( !s_pManager )
	{
		s_pManager = new CExplanationManager();
		s_pManager->MakeReadyForUse();
	}

	ParentAboveUI( s_pManager );
	return s_pManager->ShowExplanation( pszExplanation );
}

class CTooltipEditablePanel : public EditablePanel
{
public:
	DECLARE_CLASS_SIMPLE( CTooltipEditablePanel, EditablePanel );
	CTooltipEditablePanel( EMMTooltips eTipType )
		: EditablePanel( NULL, "TooltipPanel" )
		, m_eTipType( eTipType )
	{
		vgui::HScheme scheme = vgui::scheme()->LoadSchemeFromFileEx( enginevgui->GetPanel( PANEL_CLIENTDLL ), "resource/ClientScheme.res", "ClientScheme" );
		SetProportional( true );
		SetScheme( scheme );
	}

	virtual void ApplySchemeSettings( vgui::IScheme *pScheme ) OVERRIDE
	{
		BaseClass::ApplySchemeSettings( pScheme );

		KeyValuesAD pKVCond( "conditions" );
		switch ( m_eTipType )
		{
			case k_eSmallFont:	pKVCond->AddSubKey( new KeyValues( "if_small" ) ); break;
			case k_eMediumFont:	pKVCond->AddSubKey( new KeyValues( "if_medium" ) ); break;
			case k_eLargeFont:	pKVCond->AddSubKey( new KeyValues( "if_large" ) ); break;
			default: break;
		}

		LoadControlSettings( "resource/UI/MatchMakingTooltip.res", NULL, NULL, pKVCond );
	}

	virtual void OnThink() OVERRIDE
	{
		BaseClass::OnThink();
		SetMouseInputEnabled( false );
	}

private:
	EMMTooltips m_eTipType;
};

CTFTextToolTip* GetDashboardTooltip( EMMTooltips eTipType )
{
	class CTFDashboardTooltip : public CTFTextToolTip
	{
	public:
		CTFDashboardTooltip() : CTFTextToolTip( NULL, NULL )
		{}

		virtual void PerformLayout() OVERRIDE
		{
			_isDirty = true;
			CTFTextToolTip::PerformLayout();

			if ( !_makeVisible && m_pEmbeddedPanel )
				m_pEmbeddedPanel->SetVisible( false );
		}
	};

	static CTooltipEditablePanel *s_pPanels[ k_eTooltipsCount ];
	static CTFDashboardTooltip s_ToolTip[ k_eTooltipsCount ];

	if ( eTipType < 0 || eTipType >= k_eTooltipsCount )
		eTipType = k_eSmallFont;

	if ( !s_pPanels[ eTipType ] )
	{
		s_pPanels[ eTipType ] = new CTooltipEditablePanel( eTipType );
		s_pPanels[ eTipType ]->MakeReadyForUse();
		ParentAboveUI( s_pPanels[ eTipType ] );
	}

	CTFTextToolTip *pToolTip = &s_ToolTip[ eTipType ];
	pToolTip->SetTooltipDelay( 0 );
	pToolTip->SetMaxWide( 300 );
	pToolTip->SetEmbeddedPanel( s_pPanels[ eTipType ] );
	return pToolTip;
}

CExplanationManager::CExplanationManager()
	: EditablePanel( NULL, "ExplanationManager" )
{
	vgui::HScheme scheme = vgui::scheme()->LoadSchemeFromFileEx( enginevgui->GetPanel( PANEL_CLIENTDLL ), "resource/ClientScheme.res", "ClientScheme" );
	SetScheme( scheme );
	SetProportional( true );
}

CExplanationManager::~CExplanationManager()
{}

void CExplanationManager::SetParent( Panel *newParent )
{
	bool bMouseInput = IsMouseInputEnabled();
	BaseClass::SetParent( newParent );
	SetMouseInputEnabled( bMouseInput );
}

void CExplanationManager::ApplySchemeSettings( vgui::IScheme *pScheme )
{
	BaseClass::ApplySchemeSettings( pScheme );

	m_vecPopups.Purge();
	LoadControlSettings( "resource/UI/GlobalExplanations.res" );

	// Do not override GlobalExplanations.res. That file is the base game's,
	// and a partial copy would delete the Find a Match callout.
	KeyValues *pKV = new KeyValues( "TFTooCopyConfig" );
	if ( pKV->LoadFromFile( g_pFullFileSystem, "resource/ui/TFTooCopyConfig.res", "MOD" ) )
	{
		CExplanationPopup *pPopup = new CExplanationPopup( this, "TFTooCopyConfig" );
		pPopup->ApplySettings( pKV );
		// Loading ExplanationPopup.res applies that file's settings, which
		// clears explanation_title because the shared res does not have one.
		pPopup->InvalidateLayout( true, true );
		pPopup->ApplySettings( pKV );
	}
	pKV->deleteThis();

	SetMouseInputEnabled( false );
}

void CExplanationManager::OnChildAdded( VPANEL child )
{
	BaseClass::OnChildAdded( child );

	CExplanationPopup *pPopup = dynamic_cast< CExplanationPopup* >( ipanel()->GetPanel( child, GetControlsModuleName() ) );
	if ( pPopup )
	{
		m_vecPopups.AddToTail( pPopup );
	}
}

CExplanationPopup* CExplanationManager::ShowExplanation( const char* pszExplanationName )
{
	CExplanationPopup* pDesiredPopup = NULL;
	FOR_EACH_VEC( m_vecPopups, i )
	{
		auto pPopup = m_vecPopups[ i ];
		if ( FStrEq( pPopup->GetName(), pszExplanationName ) )
		{
			vgui::ivgui()->AddTickSignal( GetVPanel() );
			pDesiredPopup = pPopup;
			m_vecQueuedPopups.AddToTail( pPopup );
			PlaySoundEntry( "Hud.Hint" );
		}
		else if ( pPopup->IsVisible() )
		{
			pPopup->Hide();
		}
	}

	AssertMsg1( pDesiredPopup != NULL, "Popup '%s' not found!", pszExplanationName );
	return pDesiredPopup;
}

void CExplanationManager::OnTick()
{
	FOR_EACH_VEC( m_vecQueuedPopups, i )
	{
		SetMouseInputEnabled( true );
		m_vecQueuedPopups[ i ]->Popup();
		m_vecQueuedPopups[ i ]->SetMouseInputEnabled( true );
	}
	m_vecQueuedPopups.Purge();

	FOR_EACH_VEC( m_vecPopups, i )
	{
		if ( m_vecPopups[ i ]->IsVisible() )
		{
			return;
		}
	}

	vgui::ivgui()->RemoveTickSignal( GetVPanel() );
	SetMouseInputEnabled( false );
}
