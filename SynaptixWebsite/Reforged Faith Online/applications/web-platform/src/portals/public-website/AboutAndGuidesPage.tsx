import React, { useEffect, useMemo, useRef, useState } from 'react';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';

type GuideCategory =
  | 'All'
  | 'Races & Classes'
  | 'Combinations & Upgrades'
  | 'Warfare & Zones'
  | 'Guidelines';

interface GuideSection {
  id: string;
  category: Exclude<GuideCategory, 'All'>;
  title: string;
  subtitle: string;
  summary: string;
  content: React.ReactNode;
}

const GUIDE_SECTIONS: readonly GuideSection[] = [
  {
    id: 'races',
    category: 'Races & Classes',
    title: 'Three Races & Faction Overview',
    subtitle: 'Bellato Union · Holy Alliance Cora · Accretia Empire',
    summary: 'Core racial strengths, signature warframes, and starting headquarters on Planet Novus.',
    content: (
      <div style={{ display: 'grid', gap: '14px' }}>
        <div className="cp-metrics" style={{ marginTop: 0, paddingTop: 0, borderTop: 0 }}>
          <div className="cp-metric">
            <img
              src="/assets/races/bellato.png"
              alt="Bellato Union"
              width={32}
              height={32}
              decoding="async"
              style={{ width: '32px', height: '32px', objectFit: 'contain', marginBottom: '8px' }}
            />
            <span className="cp-metric-label">Bellato Union · Solus HQ</span>
            <strong className="cp-metric-value" style={{ fontSize: '18px' }}>
              MAU &amp; Holy Chandra
            </strong>
            <span className="cp-metric-sub">
              High-gravity engineers piloting Goliath &amp; Catapult Massive Armor Units (MAU),
              paired with versatile Holy Chandra support forces.
            </span>
          </div>
          <div className="cp-metric">
            <img
              src="/assets/races/cora.png"
              alt="Holy Alliance Cora"
              width={32}
              height={32}
              decoding="async"
              style={{ width: '32px', height: '32px', objectFit: 'contain', marginBottom: '8px' }}
            />
            <span className="cp-metric-label">Holy Alliance Cora · Disce HQ</span>
            <strong className="cp-metric-value is-gold" style={{ fontSize: '18px' }}>
              4 Grade Animus
            </strong>
            <span className="cp-metric-sub">
              Arcane disciples of Decem who summon Isis (DPS), Paimon (Tank), Hecate (Control), and
              Inanna (Healing) alongside Dark Force casters.
            </span>
          </div>
          <div className="cp-metric">
            <img
              src="/assets/races/accretia.png"
              alt="Accretia Empire"
              width={32}
              height={32}
              decoding="async"
              style={{ width: '32px', height: '32px', objectFit: 'contain', marginBottom: '8px' }}
            />
            <span className="cp-metric-label">Accretia Empire · Armistice HQ</span>
            <strong className="cp-metric-value" style={{ fontSize: '18px' }}>
              Siege Kits &amp; Launchers
            </strong>
            <span className="cp-metric-sub">
              Mechanized cybernetic legions boasting unmatched physical defense, Multi-Missile
              Launchers, and anchored Mode I/II Siege Kits.
            </span>
          </div>
        </div>
      </div>
    ),
  },
  {
    id: 'classes',
    category: 'Races & Classes',
    title: 'Class Advancement Trees (Lv. 30 & Lv. 40)',
    subtitle: 'Base Archetypes → 1st Promotion → 2nd Class Specialization',
    summary: 'Complete promotion paths across Bellato, Cora, and Accretia.',
    content: (
      <div className="cp-table-wrap">
        <table className="cp-table">
          <thead>
            <tr>
              <th>Faction</th>
              <th>Base</th>
              <th>1st Promotion (Lv. 30)</th>
              <th>2nd Promotion (Lv. 40)</th>
            </tr>
          </thead>
          <tbody>
            <tr>
              <td style={{ color: '#8fc9ea' }}>Bellato</td>
              <td>Warrior / Ranger</td>
              <td>Commando · Miller · Desperado · Sniper</td>
              <td>Berserker · Arms Man · Shield Miller · Hidden Soldier · Sentinel · Infiltrator</td>
            </tr>
            <tr>
              <td style={{ color: '#8fc9ea' }}>Bellato</td>
              <td>Spiritualist / Specialist</td>
              <td>Psyper · Chandra · Driver · Craftsman</td>
              <td>Wizard · Astraler · Holy Chandra · Armor Rider (MAU) · Mental Smith</td>
            </tr>
            <tr>
              <td style={{ color: 'var(--cora-gold)' }}>Cora</td>
              <td>Warrior / Ranger</td>
              <td>Knight · Champion · Archer · Hunter</td>
              <td>Templar · Guardian · Black Knight · Adventurer · Stealer · Assassin</td>
            </tr>
            <tr>
              <td style={{ color: 'var(--cora-gold)' }}>Cora</td>
              <td>Spiritualist / Specialist</td>
              <td>Caster · Summoner · Craftsman</td>
              <td>Warlock · Dark Priest · Grazier (Animus) · Artist</td>
            </tr>
            <tr>
              <td style={{ color: '#e66a54' }}>Accretia</td>
              <td>Warrior / Ranger</td>
              <td>Destroyer · Gladius · Gunner · Scout</td>
              <td>Punisher · Assaulter · Mercenary · Striker · Dementer · Phantom Shadow</td>
            </tr>
            <tr>
              <td style={{ color: '#e66a54' }}>Accretia</td>
              <td>Launcher / Specialist</td>
              <td>Heavy Ordnance · Engineer</td>
              <td>Annihilator (Siege Kit) · Battle Leader · Scientist</td>
            </tr>
          </tbody>
        </table>
      </div>
    ),
  },
  {
    id: 'talics',
    category: 'Combinations & Upgrades',
    title: 'Equipment Upgrades & Talic Socket Guide',
    subtitle: '+1 to +7 Hero Combination · T1–T4 Upgrade Gems',
    summary: 'How Talic crystals and Upgrade Gems scale weapons, armor, and shields.',
    content: (
      <div style={{ display: 'grid', gap: '14px' }}>
        <p style={{ margin: 0, color: 'var(--frost-200)', fontSize: '13px', lineHeight: 1.65 }}>
          Combine weapons, shields, or armor at the <strong>Hero NPC</strong> using a matching{' '}
          <strong>Talic</strong> and up to 4 <strong>Upgrade Gems (T1–T4)</strong>. Higher gem
          tiers significantly raise success rates at +4 through +7.
        </p>
        <div className="cp-table-wrap">
          <table className="cp-table">
            <thead>
              <tr>
                <th>Talic Crystal</th>
                <th>Target Slot</th>
                <th>Socket Effect</th>
              </tr>
            </thead>
            <tbody>
              <tr>
                <td style={{ color: 'var(--cora-gold)' }}>Keen Talic</td>
                <td>Weapons</td>
                <td>Increases Base Attack Power per socket (+1 to +7)</td>
              </tr>
              <tr>
                <td style={{ color: 'var(--cora-gold)' }}>Ignorant Talic</td>
                <td>Weapons</td>
                <td>Increases Force Attack Power &amp; elemental skill scaling</td>
              </tr>
              <tr>
                <td style={{ color: 'var(--cora-gold)' }}>Favor Talic</td>
                <td>Armor &amp; Shields</td>
                <td>Increases Physical &amp; Elemental Defense</td>
              </tr>
              <tr>
                <td style={{ color: 'var(--cora-gold)' }}>Mercy Talic</td>
                <td>Shoes</td>
                <td>Increases Dodge / Evasion rate</td>
              </tr>
              <tr>
                <td style={{ color: 'var(--cora-gold)' }}>Grace Talic</td>
                <td>Gloves</td>
                <td>Increases Hit Accuracy against high-evasion targets</td>
              </tr>
              <tr>
                <td style={{ color: 'var(--cora-gold)' }}>Wisdom / Darkness / Glory</td>
                <td>Helmet / Upper / Lower</td>
                <td>Debuff duration reduction, Vampire HP drain, &amp; Block rate</td>
              </tr>
            </tbody>
          </table>
        </div>
      </div>
    ),
  },
  {
    id: 'combinations',
    category: 'Combinations & Upgrades',
    title: 'Hero Combination Recipes (Weapons, Armor & Boosters)',
    subtitle: 'Type-B / Type-C Crafting · Leon Blueprints · Jetpack Upgrade',
    summary: 'Essential Hero NPC combination formulas for endgame progression.',
    content: (
      <div className="cp-table-wrap">
        <table className="cp-table">
          <thead>
            <tr>
              <th>Recipe</th>
              <th>Required Materials</th>
              <th>Output</th>
            </tr>
          </thead>
          <tbody>
            <tr>
              <td style={{ color: 'var(--cora-gold)' }}>Type-C Intense Craft</td>
              <td>Type-B Intense Gear + Excelsiar (A/B/C) + Purple/Yellow/Blue Stones</td>
              <td>Lv. 50–55 Type-C Superior Gear</td>
            </tr>
            <tr>
              <td style={{ color: 'var(--cora-gold)' }}>Leon Weapon Assembly</td>
              <td>4× Leon Blueprint Pieces (I–IV) + Weapon Excelsiar + 10M Race Currency</td>
              <td>Leon High/Medium/Low Relic Weapon</td>
            </tr>
            <tr>
              <td style={{ color: 'var(--cora-gold)' }}>Anti-Gravity Booster</td>
              <td>Lv. 40/50 Jetpack + Chaos Talic + Olive/Luster Excelsiar</td>
              <td>Slotted Anti-Gravity Booster (+Grace/Chaos)</td>
            </tr>
            <tr>
              <td style={{ color: 'var(--cora-gold)' }}>Slot Extender</td>
              <td>Slotted Gear (&lt; 7 slots) + Rare Ore / Extender Catalyst</td>
              <td>Expands empty Talic socket count up to 7</td>
            </tr>
          </tbody>
        </table>
      </div>
    ),
  },
  {
    id: 'chipwar',
    category: 'Warfare & Zones',
    title: 'Crag Mine Chip War & Holystone Protocol',
    subtitle: '06:00 · 14:00 · 22:00 UTC Tri-Faction Siege',
    summary: 'Control Terminal capture rules, Chip Bearer escort, and mining privileges.',
    content: (
      <div style={{ display: 'grid', gap: '10px', fontSize: '13px', color: 'var(--frost-200)', lineHeight: 1.65 }}>
        <p style={{ margin: 0 }}>
          Three times daily (<strong>06:00, 14:00, and 22:00 UTC</strong>), Bellato, Cora, and
          Accretia clash inside <strong>Crag Mine</strong> to destroy rival Control Terminals.
        </p>
        <ul style={{ margin: 0, paddingLeft: '18px', display: 'grid', gap: '6px' }}>
          <li>
            <strong>Control Chip &amp; Chip Bearer:</strong> Delivering the Control Chip safely to
            the Mine Core activates your faction’s race-wide <strong>Holystone Keeper</strong> buff.
          </li>
          <li>
            <strong>Auto-Mining Access:</strong> The victorious faction unlocks safe central ore
            extraction for high-purity Talics and Upgrade Gems until the next Chip War cycle.
          </li>
        </ul>
      </div>
    ),
  },
  {
    id: 'leveling',
    category: 'Warfare & Zones',
    title: 'Leveling Roadmap & Hunting Grounds (Lv. 1–65)',
    subtitle: 'HQ Outskirts → Sette → Cauldron → Ether of Heaven → Elan',
    summary: 'Recommended leveling progression and Pit Boss hunting sectors.',
    content: (
      <div className="cp-table-wrap">
        <table className="cp-table">
          <thead>
            <tr>
              <th>Level Range</th>
              <th>Primary Sector</th>
              <th>Key Targets</th>
            </tr>
          </thead>
          <tbody>
            <tr>
              <td>Lv. 1 – 30</td>
              <td>Racial HQ &amp; Settlement</td>
              <td>Flem, Wing, Young Armadillo, 1st Class Promotion Quest</td>
            </tr>
            <tr>
              <td>Lv. 30 – 45</td>
              <td>Sette Desert &amp; Crag Mine</td>
              <td>Turncoat Patrols, Assailant Bots, Strayer Pit Boss</td>
            </tr>
            <tr>
              <td>Lv. 45 – 55</td>
              <td>Cauldron Volcanic &amp; Ether of Heaven</td>
              <td>Caliana Archers/Matriarchs, Belphegor, Assassin Builders</td>
            </tr>
            <tr>
              <td>Lv. 55 – 65</td>
              <td>Elan Plateau &amp; Outcast’s Land</td>
              <td>Dagan / Dagon / Dagnu, Rock Jaw, Naroom Captains</td>
            </tr>
          </tbody>
        </table>
      </div>
    ),
  },
  {
    id: 'guidelines',
    category: 'Guidelines',
    title: 'Server Guidelines & Zero Pay-to-Win Covenant',
    subtitle: 'Fair-Play Rules · Anti-Cheat · Account Security',
    summary: 'Community conduct, cosmetic-only Web Store pledge, and security standards.',
    content: (
      <div style={{ display: 'grid', gap: '10px', fontSize: '13px', color: 'var(--frost-200)', lineHeight: 1.65 }}>
        <ul style={{ margin: 0, paddingLeft: '18px', display: 'grid', gap: '8px' }}>
          <li>
            <strong>Zero Pay-to-Win Guarantee:</strong> The Web Store exclusively offers Cosmetic
            Skins, Premium convenience, and Cash Coin. Stat weapons, armor, and Talics are earned
            strictly in-game.
          </li>
          <li>
            <strong>SynaptixGuard &amp; Fair Play:</strong> Memory injection, packet tampering, fly/wall
            exploits, and automated farming bots result in instant account termination across{' '}
            <code>Synaptix-AuthServer</code> and IP firewall blocking.
          </li>
          <li>
            <strong>Fireguard (UILock) Protection:</strong> Always initialize your in-game Bank PIN.
            You can reset it anytime via Account Security in the Game Control Panel.
          </li>
        </ul>
      </div>
    ),
  },
];

const CATEGORIES: readonly GuideCategory[] = [
  'All',
  'Races & Classes',
  'Combinations & Upgrades',
  'Warfare & Zones',
  'Guidelines',
];

export function AboutAndGuidesPage(): React.ReactElement {
  const [category, setCategory] = useState<GuideCategory>('All');
  const [search, setSearch] = useState('');
  const [expandedIds, setExpandedIds] = useState<string[]>(['races', 'talics']);
  const jumpTimerRef = useRef<number | null>(null);

  useEffect(() => {
    return () => {
      if (jumpTimerRef.current !== null) {
        window.clearTimeout(jumpTimerRef.current);
        jumpTimerRef.current = null;
      }
    };
  }, []);

  const filteredSections = useMemo(() => {
    const q = search.trim().toLowerCase();
    return GUIDE_SECTIONS.filter((sec) => {
      if (category !== 'All' && sec.category !== category) return false;
      if (!q) return true;
      return (
        sec.title.toLowerCase().includes(q) ||
        sec.subtitle.toLowerCase().includes(q) ||
        sec.summary.toLowerCase().includes(q)
      );
    });
  }, [category, search]);

  const toggleSection = (id: string): void => {
    setExpandedIds((prev) =>
      prev.includes(id) ? prev.filter((item) => item !== id) : [...prev, id]
    );
  };

  const expandAll = (): void => {
    setExpandedIds(filteredSections.map((s) => s.id));
  };

  const collapseAll = (): void => {
    setExpandedIds([]);
  };

  const jumpToSection = (id: string): void => {
    setCategory('All');
    setSearch('');
    setExpandedIds((prev) => (prev.includes(id) ? prev : [...prev, id]));
    if (jumpTimerRef.current !== null) {
      window.clearTimeout(jumpTimerRef.current);
    }
    jumpTimerRef.current = window.setTimeout(() => {
      jumpTimerRef.current = null;
      document.getElementById(`guide-${id}`)?.scrollIntoView({ behavior: 'smooth', block: 'start' });
    }, 60);
  };

  return (
    <main id="contentPage" className="pointer" tabIndex={-1} aria-label="Game Guide and Guidelines">
      <div className="page-topline">
        <span className="eyebrow">Novus Field Manual · Races, Classes, Crafting &amp; Rules</span>
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
          ← Return to Ether
        </button>
      </div>

      <div className="page-intro">
        <h2>Game Guide &amp; Guidelines</h2>
        <p>
          Expandable reference codex for all Three Faiths, Lv. 30/40 class promotions, Hero
          combinations, Talic sockets, Chip War schedules, and fair-play rules.
        </p>
      </div>

      <div
        style={{
          display: 'flex',
          flexWrap: 'wrap',
          justifyContent: 'space-between',
          alignItems: 'center',
          gap: '14px',
          marginBottom: '22px',
        }}
      >
        <div className="page-filters" style={{ marginBottom: 0, borderBottom: 0 }}>
          {CATEGORIES.map((cat) => (
            <button
              key={cat}
              type="button"
              aria-pressed={category === cat}
              onClick={() => setCategory(cat)}
            >
              {cat}
            </button>
          ))}
        </div>

        <div style={{ display: 'flex', gap: '8px', alignItems: 'center' }}>
          <input
            type="search"
            aria-label="Search game guide"
            placeholder="Search guides (e.g. Talic, MAU, Leon)..."
            value={search}
            onChange={(e) => setSearch(e.target.value)}
            style={{
              width: '230px',
              padding: '9px 12px',
              background: 'rgba(5, 10, 18, 0.72)',
              border: '1px solid var(--rule-strong)',
              color: 'var(--frost-100)',
              font: '400 12px var(--tech)',
            }}
          />
          <button
            type="button"
            className="cp-badge"
            style={{ cursor: 'pointer', padding: '9px 12px', background: 'rgba(5, 10, 18, 0.72)' }}
            onClick={expandAll}
          >
            Expand All
          </button>
          <button
            type="button"
            className="cp-badge"
            style={{ cursor: 'pointer', padding: '9px 12px', background: 'rgba(5, 10, 18, 0.72)' }}
            onClick={collapseAll}
          >
            Collapse All
          </button>
        </div>
      </div>

      <hr className="page-rule" style={{ marginTop: 0 }} />

      <div className="store-layout">
        <section style={{ display: 'grid', gap: '14px' }} aria-label="Game Guide Accordions">
          {filteredSections.length === 0 ? (
            <div className="empty-editorial">
              <h3>No matching guide entries</h3>
              <p>Try clearing your search filter or switching categories.</p>
            </div>
          ) : (
            filteredSections.map((sec) => {
              const isOpen = expandedIds.includes(sec.id);
              return (
                <article
                  key={sec.id}
                  id={`guide-${sec.id}`}
                  className="cp-showcase"
                  style={{ padding: 0, overflow: 'hidden' }}
                >
                  <button
                    type="button"
                    aria-expanded={isOpen}
                    onClick={() => toggleSection(sec.id)}
                    style={{
                      width: '100%',
                      display: 'flex',
                      justifyContent: 'space-between',
                      alignItems: 'center',
                      gap: '16px',
                      padding: '20px 24px',
                      background: 'none',
                      border: 0,
                      textAlign: 'left',
                      color: 'var(--frost-100)',
                      cursor: 'pointer',
                    }}
                  >
                    <div>
                      <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
                        {sec.category} · {sec.subtitle}
                      </span>
                      <h3 style={{ margin: '6px 0 4px', fontSize: '21px' }}>{sec.title}</h3>
                      <p className="cp-showcase-lead" style={{ fontSize: '14px' }}>
                        {sec.summary}
                      </p>
                    </div>
                    <span
                      style={{
                        flexShrink: 0,
                        width: '28px',
                        height: '28px',
                        display: 'grid',
                        placeItems: 'center',
                        border: '1px solid var(--rule-strong)',
                        color: isOpen ? 'var(--cora-gold)' : 'var(--frost-200)',
                        fontSize: '15px',
                      }}
                      aria-hidden="true"
                    >
                      {isOpen ? '−' : '+'}
                    </span>
                  </button>

                  {isOpen ? (
                    <div
                      style={{
                        padding: '0 24px 22px',
                        borderTop: '1px solid var(--rule)',
                        paddingTop: '18px',
                      }}
                    >
                      {sec.content}
                    </div>
                  ) : null}
                </article>
              );
            })
          )}
        </section>

        <aside className="order-panel" aria-label="Quick Guide Index">
          <p className="eyebrow">Quick Index</p>
          <h3>Field Manual</h3>
          <div style={{ display: 'grid', gap: '6px', marginTop: '10px' }}>
            {GUIDE_SECTIONS.map((sec) => {
              const isOpen = expandedIds.includes(sec.id);
              return (
                <button
                  key={sec.id}
                  type="button"
                  onClick={() => jumpToSection(sec.id)}
                  style={{
                    display: 'flex',
                    justifyContent: 'space-between',
                    alignItems: 'center',
                    gap: '10px',
                    padding: '9px 10px',
                    background: isOpen ? 'rgba(216, 176, 101, 0.08)' : 'rgba(4, 7, 13, 0.45)',
                    border: isOpen ? '1px solid rgba(216, 176, 101, 0.42)' : '1px solid var(--rule)',
                    color: isOpen ? 'var(--cora-gold)' : 'var(--frost-200)',
                    font: '400 11px var(--tech)',
                    textAlign: 'left',
                    cursor: 'pointer',
                  }}
                >
                  <span>{sec.title}</span>
                  <span>→</span>
                </button>
              );
            })}
          </div>
          <p className="order-note" style={{ marginTop: '16px' }}>
            Need interactive boss timers &amp; map drops? Check the{' '}
            <button
              type="button"
              onClick={() => navigateTo(ROUTES.world)}
              style={{
                background: 'none',
                border: 0,
                padding: 0,
                color: 'var(--cora-gold)',
                cursor: 'pointer',
                textDecoration: 'underline',
              }}
            >
              World Atlas
            </button>
            .
          </p>
        </aside>
      </div>
    </main>
  );
}
