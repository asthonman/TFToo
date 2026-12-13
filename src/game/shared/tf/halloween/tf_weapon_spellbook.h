//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
//=============================================================================

#ifndef TF_WEAPON_SPELLBOOK_H
#define TF_WEAPON_SPELLBOOK_H
#ifdef _WIN32
#pragma once
#endif

#include "GameEventListener.h"
#include "tf_weapon_jar.h"
#include "tf_weapon_throwable.h"
#include "tf_shareddefs.h"
#include "tf_viewmodel.h"
#include "econ_item_view.h"

#ifdef CLIENT_DLL
	#include <vgui_controls/EditablePanel.h>
	#include "hudelement.h"
	#include "econ_controls.h"
	#include "c_tf_projectile_rocket.h"
	#include "econ_notifications.h"
	#include "vgui_controls/ImagePanel.h"

	#define CTFSpellBook							C_TFSpellBook
	#define CTFProjectile_SpellFireball				C_TFProjectile_SpellFireball
	#define CTFProjectile_SpellBats					C_TFProjectile_SpellBats
	#define CTFProjectile_SpellSpawnZombie			C_TFProjectile_SpellSpawnZombie
	#define CTFProjectile_SpellSpawnHorde			C_TFProjectile_SpellSpawnHorde
	#define CTFProjectile_SpellMirv					C_TFProjectile_SpellMirv
	#define CTFProjectile_SpellPumpkin				C_TFProjectile_SpellPumpkin

	#define CTFProjectile_SpellSpawnBoss			C_TFProjectile_SpellSpawnBoss
	#define CTFProjectile_SpellMeteorShower			C_TFProjectile_SpellMeteorShower
	#define CTFProjectile_SpellHeadFate				C_TFProjectile_SpellHeadFate
	#define CTFProjectile_SpellJarateRain			C_TFProjectile_SpellJarateRain
	#define CTFProjectile_SpellLowGravity			C_TFProjectile_SpellLowGravity
	#define CTFProjectile_SpellDance				C_TFProjectile_SpellDance
	#define CTFProjectile_SpellBleed				C_TFProjectile_SpellBleed
	#define CTFProjectile_SpellTransposeTeleport	C_TFProjectile_SpellTransposeTeleport
	#define CTFProjectile_SpellLightningOrb			C_TFProjectile_SpellLightningOrb
	#define CTFProjectile_SpellVortex				C_TFProjectile_SpellVortex
	
	#define CTFProjectile_SpellKartOrb				C_TFProjectile_SpellKartOrb
	#define CTFProjectile_SpellKartBats				C_TFProjectile_SpellKartBats
	#define CTFProjectile_SpellKartMirv				C_TFProjectile_SpellKartMirv
	#define CTFProjectile_SpellKartPumpkin			C_TFProjectile_SpellKartPumpkin

	#define CTFProjectile_BallOfFire			C_TFProjectile_BallOfFire	
#else
	#include "tf_projectile_rocket.h"
#endif

#ifdef CLIENT_DLL

// For testing, hijack this basic menu but replace it later with TF specific UI
class CHudSpellMenu : public CHudElement, public vgui::EditablePanel
{
	DECLARE_CLASS_SIMPLE( CHudSpellMenu, EditablePanel );
public:
	CHudSpellMenu( const char *pElementName );
	virtual void ApplySchemeSettings( vgui::IScheme *pScheme );
	virtual bool ShouldDraw( void );
	virtual void FireGameEvent( IGameEvent *event ) OVERRIDE;
	virtual void OnTick( void ) OVERRIDE;

	void UpdateSpellText( int iSpellIndex, int iCharges );
	// Pixel size of the equipped-spell icon, so the spell menu can match its aspect.
	void GetSpellIconSize( int &iWide, int &iTall ) const
	{
		iWide = 26;
		iTall = 26;
		if ( !m_pSpellIcon )
			return;

		int x, y, w, h;
		m_pSpellIcon->GetBounds( x, y, w, h );
		if ( w > 0 && h > 0 )
		{
			iWide = w;
			iTall = h;
		}
	}

private:
	void PlaceBesideManaMeter( void );

	vgui::ImagePanel	*m_pSpellIcon;
	CExLabel			*m_pKeyBinding;

	int		m_iPrevSelectedSpell;
	float	m_iNextRollTime;
	float	m_flRollTickGap;
	bool	m_bTickSoundA;

	bool	m_bKillstreakMeterDrawing;

	int		m_iRestX;
	int		m_iRestY;
	bool	m_bRestPosSaved;
};

//=============================================================================
class CEquipSpellbookNotification : public CEconNotification
{
public:
	CEquipSpellbookNotification() : CEconNotification()
	{
		m_bHasTriggered = false;
	}

	~CEquipSpellbookNotification()
	{
		if ( !m_bHasTriggered )
		{
			m_bHasTriggered = true;
		}
	}

	virtual void MarkForDeletion()
	{
		m_bHasTriggered = true;
		CEconNotification::MarkForDeletion();
	}

	virtual EType NotificationType() { return eType_AcceptDecline; }
	virtual bool BShowInGameElements() const { return true; }

	virtual void Accept();
	virtual void Trigger() { Accept(); }
	virtual void Decline() { MarkForDeletion(); }
	virtual void UpdateTick();

	static bool IsNotificationType( CEconNotification *pNotification ) { return dynamic_cast< CEquipSpellbookNotification *>( pNotification ) != NULL; }

private:
	bool m_bHasTriggered;
};
#endif // CLIENT_DLL

#ifdef GAME_DLL
void RemoveAll2013HalloweenTeleportSpellsInMidFlight( void );
// Exchange places the way the teleport spell does when it hits a living enemy.
void WitchSwapPlacesWithEnemy( CTFPlayer *pWitch, CTFPlayer *pEnemy );
#endif

// Witch spellbook. Four blueprint slots, same idea as the chemistry set.
// The menu slot is which card is selected. The spell in that card comes from the loadout.
enum
{
	WITCH_SPELL_STEALTH = 0,
	WITCH_SPELL_TELEPORT,
	WITCH_SPELL_FIREBALL,
	WITCH_SPELL_LIGHTNING,
	WITCH_SPELL_BLASTJUMP,
	WITCH_SPELL_ATHLETIC,
	WITCH_SPELL_MIRV,
	WITCH_SPELL_BATS,
	WITCH_SPELL_OVERHEAL,
	WITCH_SPELL_METEOR,
	// Wheel of Fate. Not map-wide: tossed or a circle around the witch.
	WITCH_SPELL_HEADFATE,
	WITCH_SPELL_JARATERAIN,
	WITCH_SPELL_UBER,
	WITCH_SPELL_LOWGRAVITY,
	WITCH_SPELL_SUPERJUMP,
	WITCH_SPELL_CRITS,
	WITCH_SPELL_SUPERSPEED,
	WITCH_SPELL_BLEEDBURN,
	WITCH_SPELL_TYPE_COUNT
};

static const int WITCH_SPELL_SLOTS = 4;

int GetWitchSpellCount( void );
int WitchSpellDefaultForMenuSlot( int menuSlot );
int WitchSpellFromLogName( const char *pszLog );
const char *WitchSpellBlueprintLogName( int spell, int menuSlot );
// Blast jump is not its own card. An old blast-jump card is teleport.
// Gilded Glory, while equipped, turns that teleport into blast jump.
// UberCharge and Crit Boost are Deck of Fate cards, not loadout spells.
bool WitchReplacesTeleportWithBlastJump( CTFPlayer *pPlayer );
bool WitchSpellIsDeckOnly( int spell );
int WitchSpellEffective( int spell, CTFPlayer *pPlayer );
// The spell she can cast. A loadout edit waits for spawn or a resupply locker.
int WitchSpellInSlot( CTFPlayer *pPlayer, int menuSlot );
const char *WitchSpellHudIcon( int spell );
// Menu slot to Halloween spell index. Remote clients use the networked type for the selected slot.
int GetWitchSpellGameIndex( CTFPlayer *pPlayer, int iSlot );
int GetWitchSpellManaCost( CTFPlayer *pPlayer, int iSlot );
// L'Etranger's slower drain also cuts this, except Overheal, meteor storm,
// UberCharge, and Crit Boost. Those stay at full price.
int GetWitchSpellManaCostForPlayer( CTFPlayer *pPlayer, int iSlot );
// 0 at the start of a teleport charge, 1 after the stickybomb charge time.
float WitchTeleportChargeFraction( CTFPlayer *pPlayer );
// Base teleport cost plus up to 50 more mana at a full charge.
float GetWitchTeleportManaCost( CTFPlayer *pPlayer, int iSlot );
// Same gun. 0.6 consume rate is +40% cloak, so these spells last 1.4x as long.
// 1 for anyone who is not a Witch, or who is not holding that bonus.
float GetWitchSpellDurationScale( CTFPlayer *pPlayer );
const char *GetWitchSpellUiName( CTFPlayer *pPlayer, int iSlot );
const char *GetWitchSpellIcon( CTFPlayer *pPlayer, int iSlot );
bool IsWitchSpellStealth( CTFPlayer *pPlayer, int iSlot );
bool IsWitchSpellOverheal( CTFPlayer *pPlayer, int iSlot );
bool IsWitchSpellTeleport( CTFPlayer *pPlayer, int iSlot );
// False for stealth, athletic, blast jump, and UberCharge. Those fire on the press.
bool WitchSpellHasPreview( CTFPlayer *pPlayer, int iSlot );
// Ground circle radius. 0 if the spell is not an area effect.
float WitchSpellPreviewRadius( CTFPlayer *pPlayer, int iSlot );
bool WitchSpellIsTeamVisible( CTFPlayer *pPlayer, int iSlot );
// True when the teleport check box, 32 units along her aim, is already inside something,
// or her hull is touching a surface she is facing.
bool WitchTeleportSpawnBlocked( CTFPlayer *pPlayer );
#ifdef CLIENT_DLL
void DrawWitchSpellPreview( CTFPlayer *pWitch );
#endif

// Deck of Fate. The face-up card is dealt. DECK_NONE is the cooldown back.
enum
{
	DECK_COMMON = 0,
	DECK_RARE,
	DECK_HEADFATE,
	DECK_JARATE,
	DECK_UBER,
	DECK_LOWGRAVITY,
	DECK_SUPERJUMP,
	DECK_CRITS,
	DECK_SUPERSPEED,
	DECK_BLEED,
	DECK_DANCE,
	DECK_LUCKY,
	DECK_COUNT
};
static const int DECK_NONE = 15;

bool WitchUsingDeck( CTFPlayer *pPlayer );
bool WitchDeckOnSpecial( CTFPlayer *pPlayer );
void WitchDeckOnRelease( CTFPlayer *pPlayer );
int GetDeckShuffleCost( CTFPlayer *pPlayer );
const char *GetDeckCardIcon( CTFPlayer *pPlayer );
#ifdef GAME_DLL
void WitchDeckShuffle( CTFPlayer *pPlayer );
void WitchDeckThink( CTFPlayer *pPlayer );
#endif

//=============================================================================
//
// CTFSpellBook class.
//
class CTFSpellBook : public CTFThrowable
{
public:
	DECLARE_CLASS( CTFSpellBook, CTFThrowable );
	DECLARE_NETWORKCLASS(); 
	DECLARE_PREDICTABLE();

	CTFSpellBook();
	virtual int			GetWeaponID( void ) const			{ return TF_WEAPON_SPELLBOOK; }
	virtual const char*	GetEffectLabelText( void )			{ return "#TF_KART"; }
	virtual void		Precache( void );
	
	virtual void		PrimaryAttack();
	virtual void		ItemPostFrame( void );

	virtual void		ItemBusyFrame( void );		
	virtual void		ItemHolsterFrame( void );

	virtual bool		ShowHudElement ()								{ return false; }
	virtual bool		VisibleInWeaponSelection( void )				{ return false; }
	virtual bool		CanBeSelected( void )							{ return false; }

	bool				HasASpellWithCharges();

	virtual CBaseEntity *FireJar( CTFPlayer *pPlayer ) OVERRIDE;

	bool			CanCastSpell( CTFPlayer *pPlayer );
	void			PaySpellCost( CTFPlayer *pPlayer );
	void			ClearSpell();

	// Hack for infinite ammo
	virtual bool	IsEnergyWeapon( void ) const		{ return true; }
	float			Energy_GetMaxEnergy( void ) const	{ return 500; }
	float			Energy_GetEnergy( void ) const		{ return 500; }
	bool			Energy_FullyCharged( void ) const	{ return true; }
	bool			Energy_HasEnergy( void )			{ return true; }

	// First person cast. She casts with the gun out, so the spell throw is
	// forced on for that attack only. The book's own draw and idle stay the
	// disguise kit and are not used here.
	static void		BeginWitchSpellActivities();
	static void		EndWitchSpellActivities();
	static Activity	GetWitchSpellActivityOverride( int iTeam, Activity actBase );
	static void		PlayWitchThrowViewmodel( CTFPlayer *pPlayer );

#ifdef GAME_DLL
	void			SaveLastWeapon( CBaseCombatWeapon *pWpn ) { m_pStoredLastWpn = pWpn; }

	// Projectile Creation
	virtual void	TossJarThink( void );
	virtual void	CreateSpellRocket( const Vector &position, const QAngle &angles, const Vector &velocity, 
		const AngularImpulse &angVelocity, CBaseCombatCharacter *pOwner, const CTFWeaponInfo &weaponInfo );
	virtual void	CreateSpellJar( const Vector &position, const QAngle &angles, const Vector &velocity, 
		const AngularImpulse &angVelocity, CBaseCombatCharacter *pOwner, const CTFWeaponInfo &weaponInfo );

	// Spell Helpers
	// Think
	void			RollNewSpell( int iTier, bool bForceReroll = false );
	void			SetSelectedSpell( int index );
	void			SpeakSpellConceptIfAllowed();
	
	// Spells
	void			CastKartSpell();
	bool			CastSpell( CTFPlayer *pPlayer, int iSpellIndex );
	// Mana cast. Skips the Halloween charge check and fires immediately.
	bool			CastSpellIndex( int iSpellIndex );
	// Magic circle and the spellbook's throw. Witch only; Halloween casts do their own.
	static void		PlayWitchCastEffects( CTFPlayer *pPlayer, const char *pszCastSound );

	CHandle<CBaseCombatWeapon> m_pStoredLastWpn;

	void	RollNewSpellFinish( void );
	int		m_iNextSpell;
	int		m_iPreviouslyCastSpell;

#endif

	virtual bool CanThrowUnderWater( void ){ return true; }

#ifdef CLIENT_DLL
	float			m_flTimeNextErrorSound;
	EHANDLE			m_hHandEffectWeapon;
	HPARTICLEFFECT	m_hHandEffect;

#endif // CLIENT_DLL

	// Self Cast Spells
	static bool		CastSelfHeal( CTFPlayer *pPlayer );
	static bool		CastRocketJump( CTFPlayer *pPlayer );
	static bool		CastSelfSpeedBoost( CTFPlayer *pPlayer );
	static bool		CastSelfStealth( CTFPlayer *pPlayer );
	static bool		CastUber( CTFPlayer *pPlayer );
	static bool		CastSuperJump( CTFPlayer *pPlayer );
	static bool		CastCrits( CTFPlayer *pPlayer );
	static bool		CastSuperSpeed( CTFPlayer *pPlayer );
	static bool		CastBleedBurn( CTFPlayer *pPlayer );
	
	static bool		CastKartRocketJump( CTFPlayer *pPlayer );
	static bool		CastKartUber( CTFPlayer *pPlayer );
	static bool		CastKartBombHead( CTFPlayer *pPlayer );

	static const char* GetHandEffect( CEconItemView *pItem, int iTier );

	CNetworkVar( float, m_flTimeNextSpell );
	CNetworkVar( int, m_iSelectedSpellIndex );
	CNetworkVar( int, m_iSpellCharges );

	CNetworkVar( bool, m_bFiredAttack );
};


#ifdef GAME_DLL
CBaseEntity* CreateSpellSpawnZombie( CBaseCombatCharacter *pCaster, const Vector& vSpawnPosition, int nSkeletonType );
#endif


#endif // TF_WEAPON_SPELLBOOK_H
