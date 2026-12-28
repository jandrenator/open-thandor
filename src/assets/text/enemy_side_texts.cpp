/*
 * Open Thandor
 * File: src/assets/text/enemy_side_texts.cpp
 * The mission texts of the opposing side (Jdnr, Jan 28.12.2026; not part of the original game); see
 * include/thandor/assets/text/enemy_side_texts.h.
 */

#include <thandor/assets/text/enemy_side_texts.h>

#include <map>
#include <string>
#include <utility>

#include <thandor/assets/text/resources.h>
#include <thandor/assets/text/richtext.h>
#include <thandor/ui/frontend/campaign_factions.h>
#include <thandor/ui/frontend/common.h>
#include <thandor/ui/frontend/scenario_selection.h>

namespace {

constexpr uint32_t OPPOSING_FACTION = 3; /* both two-player campaigns: 1 and 2 play together against 3 */
constexpr uint32_t LONG_TEXT_LINE = 7;   /* level text line of the long text of faction f: 7 + f (1..7: the short one) */
constexpr uint32_t NIMM2_TITLE_FIRST = 14;
constexpr uint32_t NIMM2_TITLE_LAST = 18;

/* One mission: the level's title text index, then title, short text and long text, German and English. \u8012 is the
   line break of the text streams (RICHTEXT_OP_LINE_BREAK). A title starts with a unit the menu pages overwrite with a
   text style, as the original titles do. The long text: title, (planet), what happened since the mission before and
   why the enemy is still there, the situation, and how the mission is won and lost (the level script). */
struct EnemySideMission {
  uint32_t titleIndex;
  std::u16string titleGerman;
  std::u16string shortGerman;
  std::u16string longGerman;
  std::u16string titleEnglish;
  std::u16string shortEnglish;
  std::u16string longEnglish;
};

EnemySideMission s_Missions[] = {
    {14,
      u" Eindringlinge an der Küste",
      u"Zerschlagen Sie die feindlichen Brückenköpfe an der Küste.",
      u"Eindringlinge an der Küste\u8012Planet: Kyrrdon\u8012\u8012Die enormen Rohstoffreserven von "
      u"Kyrrdon sind für die Expansion des Imperiums der Alderaden unverzichtbar. Unsere "
      u"Besatzungstruppen haben den Planeten bereits gesichert - doch nun wagen es zwei verbündete "
      u"Einsatzverbände der Allianz, an der Küste zu landen und unsere Radarüberwachung zu unterlaufen. "
      u"Ihre Aufklärung zielt auf unseren Vorposten am Fuße des Berges sowie auf die primäre Radaranlage "
      u"auf der nördlichen Anhöhe ab, um sich den Weg ins Landesinnere freizukämpfen. Errichten Sie "
      u"umgehend Ihre Verteidigungslinie, sichern Sie beide Stellungen und vernichten Sie die "
      u"Landungskorps an der Küste, bevor sie Fuß fassen können.\u8012\u8012Auftrag: Vernichten Sie alle "
      u"Einheiten und Gebäude der beiden Angreifer. Fällt die Radaranlage auf der Anhöhe, ist die "
      u"Mission verloren.",
      u" Intruders on the Coast",
      u"Smash the enemy beachheads on the coast.",
      u"Intruders on the Coast\u8012Planet: Kyrrdon\u8012\u8012The enormous raw material reserves of "
      u"Kyrrdon are indispensable for the expansion of the Alderaden empire. Our occupation troops have "
      u"already secured the planet - but now two allied task forces of the Alliance dare to land on the "
      u"coast and slip under our radar. They are after our outpost at the foot of the mountain and the "
      u"main radar station on the northern hill, to fight their way inland. Set up your line of defence "
      u"at once, secure both positions and destroy the landing corps on the coast before they can gain a "
      u"foothold.\u8012\u8012Orders: Destroy all units and buildings of the two attackers. If the radar "
      u"station on the hill falls, the mission is lost."},
    {15,
      u" Bollwerk im Hochgebirge",
      u"Verteidigen Sie das zentrale Tanklager gegen den feindlichen Vorstoß.",
      u"Bollwerk im Hochgebirge\u8012Planet: Kyrrdon\u8012\u8012Die Brückenköpfe an der Küste sind "
      u"zerschlagen. Doch die Landung war nur die erste Welle: Während Sie am Strand kämpften, setzte "
      u"die Allianz abseits unseres Radars weitere Truppen ab.\u8012\u8012Trotz schwerer Verluste an der "
      u"Küste ist es versprengten Feindverbänden gelungen, sich mit ihnen zu vereinen und in die "
      u"unwirtliche Hochgebirgswelt vorzudringen. Unsere Sensoren melden, dass die Angreifer gezielt auf "
      u"unser Haupt-Tanklager marschieren, um unsere Nachschubwege im gesamten Sektor abzuschneiden. Die "
      u"massiven Verteidigungsanlagen rund um das Depot sind bereits in Alarmbereitschaft versetzt "
      u"worden. Verstärken Sie die Gebirgspässe, halten Sie das Tanklager um jeden Preis und reiben Sie "
      u"die vorrückenden Truppen in den Schluchten auf.\u8012\u8012Auftrag: Vernichten Sie alle "
      u"Einheiten und Gebäude der beiden Angreifer. Verlieren wir alle Xenit-Silos und Tritium-Tanks, "
      u"ist die Mission verloren.",
      u" Bulwark in the High Mountains",
      u"Defend the central tank depot against the enemy advance.",
      u"Bulwark in the High Mountains\u8012Planet: Kyrrdon\u8012\u8012The beachheads on the coast are "
      u"smashed. But the landing was only the first wave: while you fought on the beach, the Alliance "
      u"set down more troops beyond the reach of our radar.\u8012\u8012Despite heavy losses on the "
      u"coast, scattered enemy units have managed to join them and push into the inhospitable high "
      u"mountains. Our sensors report that the attackers are marching straight for our main tank depot, "
      u"to cut off our supply lines in the whole sector. The massive defences around the depot are "
      u"already on alert. Reinforce the mountain passes, hold the depot at any price and wear down the "
      u"advancing troops in the gorges.\u8012\u8012Orders: Destroy all units and buildings of the two "
      u"attackers. If we lose all xenite silos and tritium tanks, the mission is lost."},
    {16,
      u" Feuer auf dem Vulkankegel",
      u"Schützen Sie die Rohstoffminen und testen Sie die neuen Waffensysteme.",
      u"Feuer auf dem Vulkankegel\u8012Planet: Kyrrdon\u8012\u8012Das Tanklager steht, der Vorstoß im "
      u"Hochgebirge ist abgewehrt. Die Allianz hat daraus gelernt: Statt noch einmal gegen die Pässe "
      u"anzurennen, hat sie frische Verbände gelandet und unsere Gebirgsstellungen "
      u"umgangen.\u8012\u8012Der Feind hat das aktive Vulkangebiet im Landesinneren erreicht, in dem "
      u"unsere Förderanlagen die reichhaltigsten Vorkommen Kyrrdons ausbeuten. Rund um den Vulkankegel "
      u"wurde eine stark befestigte Basis errichtet, um diese Lebensader zu sichern. Unsere "
      u"Forschungsabteilung meldet zudem einen entscheidenden Durchbruch: Neue, verheerende "
      u"Waffentechnologien sind ab sofort einsatzbereit. Schlagen Sie den Angriff auf unsere "
      u"Rohstoffminen zurück und demonstrieren Sie den Eindringlingen die Überlegenheit unseres neuen "
      u"Arsenals.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der beiden Angreifer. "
      u"Verlieren wir alle Xenit-Minen und Tritium-Pumpen, ist die Mission verloren.",
      u" Fire on the Volcano",
      u"Protect the mines and test the new weapon systems.",
      u"Fire on the Volcano\u8012Planet: Kyrrdon\u8012\u8012The tank depot stands, the advance in the "
      u"high mountains has been beaten back. The Alliance has learned from it: instead of storming the "
      u"passes once more, it has landed fresh units and bypassed our mountain positions.\u8012\u8012The "
      u"enemy has reached the active volcanic area inland, where our plants exploit the richest deposits "
      u"of Kyrrdon. A heavily fortified base has been built around the volcano to secure this lifeline. "
      u"Our research department also reports a decisive breakthrough: new, devastating weapon "
      u"technologies are ready for use. Beat back the attack on our mines and show the intruders the "
      u"superiority of our new arsenal.\u8012\u8012Orders: Destroy all units and buildings of the two "
      u"attackers. If we lose all xenite mines and tritium pumps, the mission is lost."},
    {17,
      u" Beutegut im Sumpfland",
      u"Verteidigen Sie die erbeuteten Prototypen und vernichten Sie die Verfolger.",
      u"Beutegut im Sumpfland\u8012Planet: Kyrrdon\u8012\u8012Die Minen am Vulkankegel haben Sie "
      u"gehalten, aber der Preis war hoch. Für jeden Verband, den wir zerstören, landet die Allianz "
      u"einen neuen, und unsere Linien sind zu lang geworden.\u8012\u8012Nach den schweren Gefechten im "
      u"Vulkangebiet mussten sich unsere Verbände taktisch in die angrenzenden Sumpfgebiete "
      u"zurückziehen. Doch der Rückzug war kein Verlustgeschäft: Durch die Unachtsamkeit der feindlichen "
      u"Kommandeure konnten unsere Spezialkräfte mehrere Prototypen mit enormer Feuerkraft entwenden. "
      u"Nun rückt der Gegner vorsichtig in das Sumpfland vor, um diese Einheiten zu zerstören, bevor wir "
      u"ihre Technologie vollständig entschlüsseln können. Halten Sie die erbeuteten Prototypen "
      u"einsatzfähig, richten Sie ihre Waffen gegen ihre eigenen Schöpfer und vernichten Sie die "
      u"feindlichen Truppen im Morast.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der "
      u"beiden Angreifer. Verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Spoils in the Swampland",
      u"Defend the captured prototypes and destroy the pursuers.",
      u"Spoils in the Swampland\u8012Planet: Kyrrdon\u8012\u8012You held the mines at the volcano, but "
      u"the price was high. For every unit we destroy the Alliance lands a new one, and our lines have "
      u"become too long.\u8012\u8012After the heavy fighting in the volcanic area our units had to make "
      u"a tactical withdrawal into the neighbouring swamps. But the retreat was no loss: thanks to the "
      u"carelessness of the enemy commanders our special forces could steal several prototypes of "
      u"enormous firepower. Now the enemy is cautiously advancing into the swampland to destroy these "
      u"units before we can fully decipher their technology. Keep the captured prototypes operational, "
      u"turn their weapons against their own creators and destroy the enemy troops in the "
      u"mire.\u8012\u8012Orders: Destroy all units and buildings of the two attackers. If we lose all "
      u"units and buildings, the mission is lost."},
    {18,
      u" Zorn der Bedrängten",
      u"Schlagen Sie die finale Invasion auf der Insel zurück.",
      u"Zorn der Bedrängten\u8012Planet: Kyrrdon\u8012\u8012Die Verfolger sind im Sumpf stecken "
      u"geblieben, und die Prototypen haben ihre eigenen Schöpfer getroffen. Damit haben Sie uns Zeit "
      u"erkauft, mehr aber nicht: Die Allianz wirft jetzt ihre gesamte Reserve auf "
      u"Kyrrdon.\u8012\u8012Die Übermacht der Angreifer hat unsere Truppen vom Festland auf eine "
      u"vorgelagerte Insel zurückgedrängt. Hier haben sich unsere verbliebenen Streitkräfte gesammelt, "
      u"um dem letzten Ansturm entgegenzutreten. Der Feind hält uns bereits für geschlagen und rechnet "
      u"mit einer leichten Säuberungsaktion - ein fataler Fehler. Entfesseln Sie die volle Wucht unserer "
      u"versammelten Kräfte, zerschlagen Sie die Landungstruppen an den Stränden und beweisen Sie, dass "
      u"ein verwundetes Imperium am gefährlichsten ist.\u8012\u8012Auftrag: Vernichten Sie alle "
      u"Einheiten und Gebäude der beiden Angreifer. Verlieren wir alle Einheiten und Gebäude, ist die "
      u"Mission verloren.",
      u" Wrath of the Cornered",
      u"Beat back the final invasion of the island.",
      u"Wrath of the Cornered\u8012Planet: Kyrrdon\u8012\u8012The pursuers got stuck in the swamp, and "
      u"the prototypes struck their own creators. You bought us time with that, but no more: the "
      u"Alliance is now throwing its entire reserve at Kyrrdon.\u8012\u8012The superior numbers of the "
      u"attackers have driven our troops from the mainland onto an island off the coast. Here our "
      u"remaining forces have gathered to face the last onslaught. The enemy already believes us beaten "
      u"and expects an easy mopping-up operation - a fatal mistake. Unleash the full force of our "
      u"assembled troops, smash the landing forces on the beaches and prove that a wounded empire is the "
      u"most dangerous of all.\u8012\u8012Orders: Destroy all units and buildings of the two attackers. "
      u"If we lose all units and buildings, the mission is lost."},
    {43,
      u" Blockade der Togoya-Passage",
      u"Halten Sie die Blockade und überrennen Sie den Außenposten.",
      u"Blockade der Togoya-Passage\u8012\u8012Die lukrativen Handelsrouten in der Togoya-Passage sind "
      u"fest in unserer Hand! Unsere Störsender haben ihre Langstreckensensoren blind gemacht, und ihre "
      u"letzte Patrouille haben wir gerade in Einzelteile zerlegt - auch wenn dabei noch ein "
      u"verrauschter Notruf durchgekommen ist. Wie erwartet schickt das Oberkommando zwei Einsatztrupps "
      u"zu einem kleinen Außenposten in der Nähe, um die Rohstofflieferungen wieder freizukämpfen. "
      u"Zeigen Sie diesen Pfeffersäcken, wem die Passage gehört, sichern Sie unseren Inselstützpunkt und "
      u"machen Sie ihren Außenposten dem Erdboden gleich. Wegtreten !\u8012\u8012Auftrag: Vernichten Sie "
      u"alle Einheiten und Gebäude der beiden Angreifer. Verlieren wir alle Einheiten und Gebäude, ist "
      u"die Mission verloren.",
      u" Blockade of the Togoya Passage",
      u"Hold the blockade and overrun the outpost.",
      u"Blockade of the Togoya Passage\u8012\u8012The lucrative trade routes in the Togoya Passage are "
      u"firmly in our hands! Our jammers have blinded their long-range sensors, and we have just taken "
      u"their last patrol to pieces - even if a garbled distress call got through. As expected, high "
      u"command is sending two task forces to a small outpost nearby to fight the raw material "
      u"deliveries free. Show these moneybags who owns the passage, secure our island base and raze "
      u"their outpost to the ground. Dismissed!\u8012\u8012Orders: Destroy all units and buildings of "
      u"the two attackers. If we lose all units and buildings, the mission is lost."},
    {44,
      u" Rückzug in die Höhen",
      u"Decken Sie den Rückzug ins Gebirge und stoppen Sie die Landungstruppen.",
      u"Rückzug in die Höhen\u8012\u8012Gute Arbeit auf den Inseln, aber das war erst das Vorspiel ! Die "
      u"beiden Einsatztrupps sind Geschichte, doch ihr Notruf hat das Oberkommando erreicht, und das "
      u"schickt gleich die nächsten Verbände hinterher.\u8012\u8012Unser kleiner Außenposten hat sie "
      u"lange genug aufgehalten, während unsere Hauptstreitmacht an die Küste verlegt hat und sich nun "
      u"in den Bergen sammelt. Jetzt landen zwei feindliche Verbände am Strand, um das Terrain zu "
      u"sondieren und uns den Zugriff auf die Rohstoffvorkommen abzuschneiden. Halten Sie die "
      u"Küstenlinie, decken Sie die Verlegung unserer Truppen in die Berge und lassen Sie dieses "
      u"arrogante Militär für jeden Meter Boden bluten. Wegtreten !\u8012\u8012Auftrag: Vernichten Sie "
      u"alle Einheiten und Gebäude der beiden Angreifer. Verlieren wir alle Einheiten und Gebäude, ist "
      u"die Mission verloren.",
      u" Retreat to the Heights",
      u"Cover the retreat into the mountains and stop the landing troops.",
      u"Retreat to the Heights\u8012\u8012Good work on the islands, but that was only the prelude! The "
      u"two task forces are history, but their distress call reached high command, and it is sending the "
      u"next units right after them.\u8012\u8012Our small outpost held them up long enough while our "
      u"main force moved to the coast and is now gathering in the mountains. Now two enemy units are "
      u"landing on the beach to probe the terrain and cut us off from the raw material deposits. Hold "
      u"the coastline, cover the move of our troops into the mountains and make this arrogant military "
      u"bleed for every metre of ground. Dismissed!\u8012\u8012Orders: Destroy all units and buildings "
      u"of the two attackers. If we lose all units and buildings, the mission is lost."},
    {45,
      u" Schatten im Gebirge",
      u"Nutzen Sie das Straßennetz und vernichten Sie die Jäger im Gebirge.",
      u"Schatten im Gebirge\u8012\u8012Respekt ! An der Küste haben Sie ihnen eine blutige Nase geholt. "
      u"Aufgegeben haben sie trotzdem nicht: Statt der schweren Landungstruppen schicken sie jetzt "
      u"Gebirgsjäger, die uns hier oben aufspüren sollen.\u8012\u8012Unser Maulwurf in ihrer "
      u"Kommandozentrale ist Gold wert - wir wussten schon von ihrem Anmarsch, bevor ihre Befehle "
      u"überhaupt über das CommSignal gingen. Unsere Pioniere haben in den abgelegenen Bergen bereits "
      u"ein ausgebautes Straßennetz angelegt, über das wir uns im unwegsamen Gelände deutlich schneller "
      u"bewegen können als ihre schweren Verbände. Allerdings sind die Rohstoffvorkommen hier oben "
      u"extrem rar, gehen Sie also sparsam mit Ihren Mitteln um. Zu allem Überfluss haben unsere "
      u"jüngsten Tetra-Band-Tests hohe Energiewerte freigesetzt und unsere Position an ihre "
      u"Langstreckensensoren verraten. Nutzen Sie unsere Straßen für schnelle Hinterhalte und sorgen Sie "
      u"dafür, dass keiner von ihnen das Gebirge verlässt !\u8012\u8012Auftrag: Vernichten Sie alle "
      u"Einheiten und Gebäude der beiden Angreifer. Verlieren wir alle Einheiten und Gebäude, ist die "
      u"Mission verloren.",
      u" Shadows in the Mountains",
      u"Use the road network and destroy the hunters in the mountains.",
      u"Shadows in the Mountains\u8012\u8012Respect! You gave them a bloody nose on the coast. They have "
      u"not given up, though: instead of the heavy landing troops they are now sending mountain troops "
      u"to track us down up here.\u8012\u8012Our mole in their command centre is worth his weight in "
      u"gold - we knew of their approach before their orders even went out over the CommSignal. Our "
      u"engineers have already built a road network in the remote mountains, on which we can move "
      u"through the rough terrain much faster than their heavy units. The raw material deposits up here "
      u"are extremely scarce, however, so be thrifty with your means. To make matters worse, our latest "
      u"Tetra-Band tests released high energy readings and gave away our position to their long-range "
      u"sensors. Use our roads for quick ambushes and see to it that none of them leaves the "
      u"mountains!\u8012\u8012Orders: Destroy all units and buildings of the two attackers. If we lose "
      u"all units and buildings, the mission is lost."},
    {46,
      u" Das Anuma-Massiv",
      u"Verteidigen Sie die geheime Forschungsanlage im ewigen Eis.",
      u"Das Anuma-Massiv\u8012\u8012Es wird ernst ! Die Gebirgsjäger sind aufgerieben, aber ihre letzte "
      u"Meldung mit unseren Tetra-Band-Werten kam noch durch. Jetzt setzt das Oberkommando alles auf "
      u"eine Karte.\u8012\u8012Unsere Ingenieure stehen kurz vor dem Durchbruch bei der neuen "
      u"Tetra-Band-Waffe - finanziert und ausgerüstet über Kanäle, von denen unsere Feinde nicht einmal "
      u"zu träumen wagen. Doch ihre Spionage-Satelliten haben unsere geheime Forschungsanlage in den "
      u"eisigen Höhen des Anuma-Massivs aufgespürt. Jetzt rücken zwei abgeschnittene Feindverbände ohne "
      u"Nachschub durch die Gletscherpässe vor, um das Labor zu vernichten. Unsere Festung ist schwer "
      u"einzunehmen, aber unterschätzen Sie ihre Verzweiflung nicht. Halten Sie die Stellung im Eis, bis "
      u"unsere neue Waffe einsatzbereit ist !\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und "
      u"Gebäude der beiden Angreifer. Wird die Forschungsanlage (Laserspule) zerstört, ist die Mission "
      u"verloren.",
      u" The Anuma Massif",
      u"Defend the secret research site in the eternal ice.",
      u"The Anuma Massif\u8012\u8012It is getting serious! The mountain troops are wiped out, but their "
      u"last report with our Tetra-Band readings still got through. Now high command is staking "
      u"everything on one card.\u8012\u8012Our engineers are close to the breakthrough with the new "
      u"Tetra-Band weapon - financed and equipped through channels our enemies would not even dare to "
      u"dream of. But their spy satellites have found our secret research site in the icy heights of the "
      u"Anuma Massif. Now two cut-off enemy units without supplies are advancing through the glacier "
      u"passes to destroy the laboratory. Our fortress is hard to take, but do not underestimate their "
      u"desperation. Hold the position in the ice until our new weapon is ready!\u8012\u8012Orders: "
      u"Destroy all units and buildings of the two attackers. If the research site (laser coil) is "
      u"destroyed, the mission is lost."}
};

std::u16string s_campaignNimm2German = u"Die Verteidigung von Kyrrdon";
std::u16string s_campaignNimm2English = u"The Defence of Kyrrdon";
std::u16string s_campaignLukeGerman = u"Freiheitskampf der Piraten";
std::u16string s_campaignLukeEnglish = u"The Pirates' Fight for Freedom";

uint16_t *Units(std::u16string &text)
{
  return reinterpret_cast<uint16_t *>(text.data());
}

EnemySideMission *FindMission(uint32_t titleIndex)
{
  for (EnemySideMission &mission : s_Missions) {
    if (mission.titleIndex == titleIndex) {
      return &mission;
    }
  }
  return nullptr;
}

/* The plain name of a faction colour: its name text without the leading colour record. */
std::u16string ColourName(uint32_t colourIndex)
{
  const uint16_t *text = TextResource_Resolve(TEXT_ID_FACTION_NAME_BASE + (int)colourIndex);
  if ((text[0] & 0x8000) != 0) {
    for (int unit = 0; unit < RICHTEXT_RECORD_UNITS_LITERAL_COLOR; unit++) {
      if (text[unit] == 0) {
        return std::u16string();
      }
    }
    text += RICHTEXT_RECORD_UNITS_LITERAL_COLOR;
  }
  return std::u16string(reinterpret_cast<const char16_t *>(text));
}

bool IsLetter(char16_t unit)
{
  return (unit >= u'a' && unit <= u'z') || (unit >= u'A' && unit <= u'Z') || (unit >= 0xC0 && unit <= 0xFF);
}

} // namespace

bool EnemySideTexts_Has(uint32_t titleIndex,uint32_t faction)
{
  return (faction == OPPOSING_FACTION) && (FindMission(titleIndex) != nullptr);
}

uint16_t *EnemySideTexts_Title(uint32_t titleIndex)
{
  EnemySideMission *mission = FindMission(titleIndex);
  if (mission == nullptr) {
    return nullptr;
  }
  return Units(TextResource_ProjectTextsAreGerman() ? mission->titleGerman : mission->titleEnglish);
}

TextResourceId EnemySideTexts_CampaignTitle(uint32_t titleIndex)
{
  return (titleIndex <= NIMM2_TITLE_LAST) ? TEXT_ID_ENEMY_SIDE_CAMPAIGN_NIMM2 : TEXT_ID_ENEMY_SIDE_CAMPAIGN_LUKE;
}

bool EnemySideTexts_TryResolve(TextResourceId resourceId,uint16_t **outText)
{
  if (resourceId == TEXT_ID_ENEMY_SIDE_CAMPAIGN_NIMM2) {
    *outText = Units(TextResource_ProjectTextsAreGerman() ? s_campaignNimm2German : s_campaignNimm2English);
    return true;
  }
  if (resourceId == TEXT_ID_ENEMY_SIDE_CAMPAIGN_LUKE) {
    *outText = Units(TextResource_ProjectTextsAreGerman() ? s_campaignLukeGerman : s_campaignLukeEnglish);
    return true;
  }
  if (resourceId < TEXT_ID_LEVEL_DESCRIPTION_BASE) {
    return false;
  }
  const uint32_t offset = (uint32_t)resourceId - (uint32_t)TEXT_ID_LEVEL_DESCRIPTION_BASE;
  const uint32_t line = offset % (uint32_t)TEXT_ID_LEVEL_DESCRIPTION_STRIDE;
  if ((line != OPPOSING_FACTION) && (line != OPPOSING_FACTION + LONG_TEXT_LINE)) {
    return false;
  }
  EnemySideMission *mission = FindMission(offset / (uint32_t)TEXT_ID_LEVEL_DESCRIPTION_STRIDE);
  if (mission == nullptr) {
    return false;
  }
  const bool german = TextResource_ProjectTextsAreGerman();
  if (line == OPPOSING_FACTION) {
    *outText = Units(german ? mission->shortGerman : mission->shortEnglish);
  }
  else {
    *outText = Units(german ? mission->longGerman : mission->longEnglish);
  }
  return true;
}

uint16_t *EnemySideTexts_NameNimm2Enemy(TextResourceId resourceId,uint16_t *text)
{
  if ((resourceId < TEXT_ID_LEVEL_DESCRIPTION_BASE + TEXT_ID_LEVEL_DESCRIPTION_STRIDE * (int)NIMM2_TITLE_FIRST) ||
      (resourceId >= TEXT_ID_LEVEL_DESCRIPTION_BASE + TEXT_ID_LEVEL_DESCRIPTION_STRIDE * (int)(NIMM2_TITLE_LAST + 1))) {
    return text;
  }
  return EnemySideTexts_NameEnemy(text);
}

uint16_t *EnemySideTexts_NameEnemy(uint16_t *text)
{
  static std::map<std::pair<const uint16_t *,uint32_t>,std::u16string> s_renamed;
  const uint32_t colour = CampaignFactions_Nimm2EnemyColour();

  if ((text == nullptr) || (colour < 1) || (colour > 7)) {
    return text; /* grey: the Golrathen of the original texts */
  }
  const auto key = std::make_pair(static_cast<const uint16_t *>(text),colour);
  auto found = s_renamed.find(key);
  if (found == s_renamed.end()) {
    std::u16string renamed(reinterpret_cast<const char16_t *>(text));
    const std::u16string name = ColourName(colour);
    size_t start = 0;
    /* every form of the name in the five languages: Golrathen, Golraten, Golraths, Golrati ... */
    while (!name.empty() && (start = renamed.find(u"Golrat",start)) != std::u16string::npos) {
      size_t end = start;
      while ((end < renamed.size()) && IsLetter(renamed[end])) {
        end++;
      }
      renamed.replace(start,end - start,name);
      start += name.size();
    }
    found = s_renamed.emplace(key,std::move(renamed)).first;
  }
  return reinterpret_cast<uint16_t *>(found->second.data());
}
