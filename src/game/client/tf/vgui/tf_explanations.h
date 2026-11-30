//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Global explanation popups and the text tooltips those panels share.
// This used to live on the matchmaking dashboard.
//
//=============================================================================//

#ifndef TF_EXPLANATIONS_H
#define TF_EXPLANATIONS_H
#ifdef _WIN32
#pragma once
#endif

#include <vgui_controls/EditablePanel.h>

class CExplanationPopup;
class CTFTextToolTip;

enum EMMTooltips
{
	k_eSmallFont = 0,
	k_eMediumFont,
	k_eLargeFont,
	k_eTooltipsCount
};

// Parent a popup to the main menu (or the viewport) so it draws above the UI
// without the matchmaking dashboard.
void ParentAboveUI( vgui::Panel *pChild );

CExplanationPopup* ShowDashboardExplanation( const char* pszExplanation );
CTFTextToolTip* GetDashboardTooltip( EMMTooltips eTipType );

using namespace vgui;

class CExplanationManager : public EditablePanel
{
	DECLARE_CLASS_SIMPLE( CExplanationManager, EditablePanel );
public:
	CExplanationManager();
	virtual ~CExplanationManager();

	virtual void SetParent( Panel *newParent ) OVERRIDE;
	virtual void ApplySchemeSettings( vgui::IScheme *pScheme ) OVERRIDE;
	virtual void OnChildAdded( VPANEL child ) OVERRIDE;
	virtual void OnTick() OVERRIDE;

	CExplanationPopup* ShowExplanation( const char* pszExplanationName );

private:
	CUtlVector< CExplanationPopup* > m_vecPopups;
	CUtlVector< CExplanationPopup* > m_vecQueuedPopups;
};

#endif // TF_EXPLANATIONS_H
