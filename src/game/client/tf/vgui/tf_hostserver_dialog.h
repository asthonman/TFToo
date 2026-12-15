//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Listen-server dialog that does not rebuild or leak a map list.
//
//=============================================================================//

#ifndef TF_HOSTSERVER_DIALOG_H
#define TF_HOSTSERVER_DIALOG_H
#ifdef _WIN32
#pragma once
#endif

#include "vgui_controls/Frame.h"
#include "utlstring.h"
#include "utlvector.h"
#include "filesystem.h"

namespace vgui
{
	class ListPanel;
	class TextEntry;
	class Button;
	class Label;
}

class CTFHostServerDialog : public vgui::Frame
{
	DECLARE_CLASS_SIMPLE( CTFHostServerDialog, vgui::Frame );

public:
	CTFHostServerDialog( vgui::Panel *parent );
	virtual ~CTFHostServerDialog();

	virtual void PerformLayout() OVERRIDE;
	virtual void OnTick() OVERRIDE;
	virtual void OnCommand( const char *command ) OVERRIDE;
	virtual void OnKeyCodeTyped( vgui::KeyCode code ) OVERRIDE;

	MESSAGE_FUNC_INT( OnItemSelected, "ItemSelected", itemID );

private:
	enum EMapLoadState
	{
		k_eMapsIdle = 0,
		k_eMapsScan,
		k_eMapsFill,
		k_eMapsDone
	};

	void BeginScan();
	void AddMapName( const char *pszFilename );
	void UniqueMaps();
	void AddMapRow( int nIndex );
	void FinishFill();
	void UpdateStartEnabled();
	void StartServer();

	vgui::ListPanel *m_pMapList;
	vgui::Label *m_pHostnameLabel;
	vgui::TextEntry *m_pHostname;
	vgui::Label *m_pPasswordLabel;
	vgui::TextEntry *m_pPassword;
	vgui::Label *m_pMaxPlayersLabel;
	vgui::TextEntry *m_pMaxPlayers;
	vgui::Button *m_pStartButton;
	vgui::Button *m_pCancelButton;

	CUtlVector< CUtlString > m_vecMaps;
	CUtlString m_sSavedMap;
	FileFindHandle_t m_hFind;
	const char *m_pszFind;
	EMapLoadState m_eState;
	int m_nFillIndex;
	bool m_bUserPicked;
	bool m_bApplyingSelection;
};

void OpenTFHostServerDialog();

#endif
