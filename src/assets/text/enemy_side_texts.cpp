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

constexpr uint32_t LONG_TEXT_LINE = 7;   /* level text line of the long text of faction f: 7 + f (1..7: the short one) */
constexpr uint32_t NIMM2_TITLE_FIRST = 14;
constexpr uint32_t NIMM2_TITLE_LAST = 18;
constexpr uint32_t LUKE_TITLE_FIRST = 43;
constexpr uint32_t LUKE_TITLE_LAST = 46;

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
  uint32_t factions = 1u << 3;    /* bit f: faction f of the opposing side the texts are written for */
  bool shortIsObjective = true;   /* the objective line in the game shows the short text; false: the generated goal
                                     (a building of Ares to destroy) says more */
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
      u"destroyed, the mission is lost."},
    /* the main campaign, in the order of its levels (s01 to s25) */
    {50,
      u" Verteidigung der Inselketten",
      u"Halten Sie die Inseln und zerschlagen Sie die Landungskorps.",
      u"Verteidigung der Inselketten\u8012Planet: Thorgon\u8012Klima: gemäßigt\u8012\u8012Die Allianz "
      u"von Avares (ARES) hat einen Großangriff auf den Planeten Thorgon gestartet, um unseren "
      u"strategisch wichtigen Raumhafen in ihre Gewalt zu bringen. Mehrere alliierte Landungskorps sind "
      u"bereits auf den verstreut liegenden Inseln vor der Küste niedergegangen, um Brückenköpfe zu "
      u"errichten. Mobilisieren Sie Ihre Garnisonen, rüsten Sie Ihre Fahrzeugverbände auf und "
      u"zerschlagen Sie den feindlichen Brückenkopf, bevor ARES seine Stellung ausbauen "
      u"kann.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. Verlieren wir "
      u"alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Defence of the Islands",
      u"Hold the islands and smash the landing corps.",
      u"Defence of the Islands\u8012Planet: Thorgon\u8012Climate: moderate\u8012\u8012The Alliance of "
      u"Avares (ARES) has launched a major attack on the planet Thorgon to seize our strategically "
      u"important spaceport. Several allied landing corps have already come down on the scattered "
      u"islands off the coast to set up bridgeheads. Mobilise your garrisons, build up your vehicle "
      u"units and smash the enemy bridgehead before ARES can expand its position.\u8012\u8012Orders: "
      u"Destroy all units and buildings of ARES. If we lose all units and buildings, the mission is "
      u"lost.",
      0x04,true},
    {21,
      u" Sperre im Canyon",
      u"Sperren Sie den Canyon für den Nachschub der ARES.",
      u"Sperre im Canyon\u8012Planet: Thorgon\u8012Klima: gemäßigt\u8012\u8012Ihr Brückenkopf ist "
      u"zerschlagen, doch ARES hat mehr Landungskorps abgesetzt, als wir angreifen konnten. Die übrigen "
      u"Inseln sind in feindlicher Hand, und die Flotte bringt bereits Material für die Invasion des "
      u"Raumhafens an Land.\u8012\u8012Für diesen Nachschub gibt es nur einen brauchbaren Weg: den "
      u"Canyon. ARES hat dort ein Lager errichtet, um die Route zu sichern. Unser Stützpunkt liegt ganz "
      u"in der Nähe, und aus Ihrer neuen Panzerfabrik rollen bald die ersten schweren Fahrzeuge. "
      u"Sperren Sie den Canyon, überfallen Sie das Lager und schneiden Sie die Angreifer von ihrer "
      u"Versorgung ab.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. "
      u"Verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Canyon Blockade",
      u"Close the canyon to the ARES supplies.",
      u"Canyon Blockade\u8012Planet: Thorgon\u8012Climate: moderate\u8012\u8012Their bridgehead is "
      u"smashed, but ARES has landed more corps than we could attack. The other islands are in enemy "
      u"hands, and the fleet is already bringing ashore material for the invasion of the "
      u"spaceport.\u8012\u8012There is only one usable route for these supplies: the canyon. ARES has "
      u"set up a camp there to secure it. Our base is close by, and the first heavy vehicles will soon "
      u"roll out of your new tank factory. Close the canyon, raid the camp and cut the attackers off "
      u"from their supplies.\u8012\u8012Orders: Destroy all units and buildings of ARES. If we lose all "
      u"units and buildings, the mission is lost.",
      0x04,true},
    {51,
      u" Verteidigung des Raumhafens",
      u"Halten Sie die letzte Militärbastion vor dem Raumhafen.",
      u"Verteidigung des Raumhafens\u8012Planet: Thorgon\u8012Klima: gemäßigt\u8012\u8012Der Canyon ist "
      u"gesperrt, aber ARES hat seinen Nachschub inzwischen auf dem Luftweg "
      u"herangeführt.\u8012\u8012Die Lage auf Thorgon ist kritisch. ARES hat die umliegenden Inseln "
      u"überrannt und rückt nun auf unsere letzte schwer befestigte Militärbasis auf der Anhöhe vor dem "
      u"Raumhafen vor. Fällt diese Bastion, geht der gesamte Planet verloren. Bauen Sie Ihre "
      u"Verteidigungslinien aus, setzen Sie Ihre schweren Panzer und Flugabwehrstellungen effektiv ein "
      u"und schlagen Sie den Hauptangriff der Allianz zurück.\u8012\u8012Auftrag: Vernichten Sie alle "
      u"Einheiten und Gebäude der ARES. Verlieren wir alle Einheiten und Gebäude, ist die Mission "
      u"verloren.",
      u" Defence of the Spaceport",
      u"Hold the last military bastion before the spaceport.",
      u"Defence of the Spaceport\u8012Planet: Thorgon\u8012Climate: moderate\u8012\u8012The canyon is "
      u"closed, but ARES has meanwhile brought in its supplies by air.\u8012\u8012The situation on "
      u"Thorgon is critical. ARES has overrun the surrounding islands and is now advancing on our last "
      u"heavily fortified military base on the hill before the spaceport. If this bastion falls, the "
      u"whole planet is lost. Extend your lines of defence, make good use of your heavy tanks and "
      u"anti-aircraft positions and beat back the main attack of the Alliance.\u8012\u8012Orders: "
      u"Destroy all units and buildings of ARES. If we lose all units and buildings, the mission is "
      u"lost.",
      0x04,true},
    {70,
      u" Erster Konflikt auf Gotol",
      u"Sichern Sie unseren Sektor auf Gotol.",
      u"Erster Konflikt auf Gotol\u8012Planet: Gotol\u8012Klima: Wüste\u8012\u8012Die Bastion auf der "
      u"Anhöhe hat dem Hauptangriff getrotzt. Doch ARES hat den Raumhafen aus dem Orbit abgeriegelt, "
      u"und ohne Nachschub mussten unsere Truppen Thorgon räumen.\u8012\u8012Nach dem Verlust von "
      u"Thorgon hat ARES nun Truppen auf dem strategisch wichtigen Wüstenplaneten Gotol abgesetzt und "
      u"ein Basislager nahe unserer Stellungen errichtet. In diesem Sektor stehen Thoraner und Avares "
      u"Seite an Seite: Gegen den gemeinsamen Feind ruhen die alten Ansprüche. Um unsere Stellung auf "
      u"Gotol nicht zu gefährden, müssen wir den neuen Landungsstützpunkt von ARES sofort "
      u"ausschalten.\u8012\u8012Auftrag: Zerstören Sie das Hauptquartier der ARES. Verlieren wir oder "
      u"unsere Verbündeten alle Einheiten und Gebäude, ist die Mission verloren.",
      u" First Conflict on Gotol",
      u"Secure our sector on Gotol.",
      u"First Conflict on Gotol\u8012Planet: Gotol\u8012Climate: desert\u8012\u8012The bastion on the "
      u"hill withstood the main attack. But ARES sealed off the spaceport from orbit, and without "
      u"supplies our troops had to leave Thorgon.\u8012\u8012After the loss of Thorgon, ARES has now "
      u"landed troops on the strategically important desert planet Gotol and set up a base camp close "
      u"to our positions. In this sector the Thoranians and the Avares stand side by side: against the "
      u"common enemy the old claims are at rest. If our position on Gotol is not to be endangered, we "
      u"must knock out the new ARES landing base at once.\u8012\u8012Orders: Destroy the ARES "
      u"headquarters. If we or our allies lose all units and buildings, the mission is lost.",
      0x0c,false},
    {71,
      u" Oranges Tritium",
      u"Verteidigen Sie die eroberten Tritiumpumpen im Süden.",
      u"Oranges Tritium\u8012Planet: Gotol\u8012Klima: Wüste\u8012\u8012Das Basislager der ARES stand "
      u"in Flammen, doch aus dem Orbit kamen frische Truppen nach.\u8012\u8012Zwar konnte ARES unseren "
      u"Vorposten im Landungs-Sektor überrennen, doch unser sofortiger Gegenschlag war ein voller "
      u"Erfolg: Wir haben die feindlichen Tritiumpumpen im Südsektor erobert! Ohne diesen Nachschub "
      u"wird den Alliierten bald der Treibstoff ausgehen. Bereiten Sie sich auf einen verzweifelten "
      u"Gegenangriff von ARES vor und halten Sie die Förderanlagen im Süden um jeden "
      u"Preis.\u8012\u8012Auftrag: Zerstören Sie das Hauptquartier der ARES. Erreicht ARES eine "
      u"Tritiumförderung von 260 T/T oder verlieren wir alle Einheiten und Gebäude, ist die Mission "
      u"verloren.",
      u" Orange Tritium",
      u"Defend the captured tritium pumps in the south.",
      u"Orange Tritium\u8012Planet: Gotol\u8012Climate: desert\u8012\u8012The ARES base camp went up in "
      u"flames, but fresh troops followed from orbit.\u8012\u8012ARES may have overrun our outpost in "
      u"the landing sector, but our immediate counter-attack was a complete success: we have captured "
      u"the enemy tritium pumps in the south sector! Without these supplies the Allies will soon run "
      u"out of fuel. Prepare for a desperate counter-attack by ARES and hold the pumps in the south at "
      u"any price.\u8012\u8012Orders: Destroy the ARES headquarters. If ARES reaches a tritium "
      u"production of 260 T/T or we lose all units and buildings, the mission is lost.",
      0x0c,false},
    {72,
      u" Rotes Tritium",
      u"Verteidigen Sie die eroberten Tritiumpumpen im Westen.",
      u"Rotes Tritium\u8012Planet: Gotol\u8012Klima: Wüste\u8012\u8012Das Basislager der ARES stand in "
      u"Flammen, doch aus dem Orbit kamen frische Truppen nach.\u8012\u8012Nach dem Fall unseres Lagers "
      u"im Landungs-Sektor haben unsere Verbände sofort zurückgeschlagen und die strategisch wichtigen "
      u"Tritiumpumpen im Westsektor unter unsere Kontrolle gebracht. ARES leidet bereits unter akutem "
      u"Energiemangel und wird alles daransetzen, die Anlagen zurückzuerobern. Befestigen Sie den "
      u"Westsektor und wehren Sie alle Rückeroberungsversuche ab.\u8012\u8012Auftrag: Zerstören Sie das "
      u"Hauptquartier der ARES. Erreicht ARES eine Tritiumförderung von 260 T/T oder verlieren wir alle "
      u"Einheiten und Gebäude, ist die Mission verloren.",
      u" Red Tritium",
      u"Defend the captured tritium pumps in the west.",
      u"Red Tritium\u8012Planet: Gotol\u8012Climate: desert\u8012\u8012The ARES base camp went up in "
      u"flames, but fresh troops followed from orbit.\u8012\u8012After the fall of our camp in the "
      u"landing sector our units struck back at once and brought the strategically important tritium "
      u"pumps in the west sector under our control. ARES is already suffering from an acute lack of "
      u"energy and will do everything to recapture the pumps. Fortify the west sector and beat off "
      u"every attempt to retake it.\u8012\u8012Orders: Destroy the ARES headquarters. If ARES reaches a "
      u"tritium production of 260 T/T or we lose all units and buildings, the mission is lost.",
      0x0c,false},
    {73,
      u" Staudamm-Sicherung",
      u"Verteidigen Sie das Gebiet um den Staudamm.",
      u"Staudamm-Sicherung\u8012Planet: Gotol\u8012Klima: Wüste\u8012\u8012Ohne unsere Pumpen geht ARES "
      u"auf Gotol der Treibstoff aus. Statt abzuziehen, suchen sie nun einen anderen Weg, diesen Krieg "
      u"zu gewinnen.\u8012\u8012Unsere Aufklärung hat herausgefunden, dass ARES einen Vorstoß auf den "
      u"großen Staudamm plant. Offensichtlich wollen sie den Damm sprengen, um eine alte, versunkene "
      u"Forschungsbasis aus den Tagen der alten Allianz auf dem Grund des Stausees freizulegen. Wir "
      u"dürfen nicht zulassen, dass diese vergessenen Technologien in ihre Hände fallen. Sichern Sie "
      u"das gesamte Areal rund um den Staudamm und stoppen Sie die feindlichen "
      u"Pioniere.\u8012\u8012Auftrag: Zerstören Sie das Hauptquartier der ARES. Verlieren wir alle "
      u"Einheiten und Gebäude, ist die Mission verloren.",
      u" Securing the Dam",
      u"Defend the area around the dam.",
      u"Securing the Dam\u8012Planet: Gotol\u8012Climate: desert\u8012\u8012Without our pumps ARES is "
      u"running out of fuel on Gotol. Instead of leaving, they are now looking for another way to win "
      u"this war.\u8012\u8012Our reconnaissance has found out that ARES is planning an advance on the "
      u"great dam. They obviously want to blow it up to uncover an old, sunken research base from the "
      u"days of the old Alliance at the bottom of the reservoir. We must not let these forgotten "
      u"technologies fall into their hands. Secure the whole area around the dam and stop the enemy "
      u"engineers.\u8012\u8012Orders: Destroy the ARES headquarters. If we lose all units and "
      u"buildings, the mission is lost.",
      0x04,false},
    {74,
      u" Zugriff auf alte Technologie",
      u"Stören Sie den Ausbau der alten Basis und erobern Sie die Forschung.",
      u"Zugriff auf alte Technologie\u8012Planet: Gotol\u8012Klima: Wüste\u8012\u8012Den Angriff auf "
      u"den Staudamm haben Sie abgewehrt, doch im Schutz der Kämpfe kam ein Sprengkommando bis an die "
      u"Mauer.\u8012\u8012ARES ist es gelungen, den Staudamm zu sprengen und die alte Forschungsstation "
      u"wieder in Betrieb zu nehmen. Derzeit bauen sie ihre Infrastruktur massiv aus, um ihre "
      u"Machtposition auf Gotol zu zementieren und neue Laser- und Ionentechnologien zu entwickeln. "
      u"Greifen Sie die unfertige Basis an, unterbinden Sie den weiteren Ausbau und bringen Sie die "
      u"Forschungsergebnisse in unseren Besitz.\u8012\u8012Auftrag: Zerstören Sie das Hauptquartier der "
      u"ARES. Besitzt ARES 2 Hauptquartiere, 4 Kraftwerke und 3 Xenitminen oder verlieren wir alle "
      u"Einheiten und Gebäude, ist die Mission verloren.",
      u" Access to Old Technology",
      u"Disrupt the expansion of the old base and capture the research.",
      u"Access to Old Technology\u8012Planet: Gotol\u8012Climate: desert\u8012\u8012You beat off the "
      u"attack on the dam, but under cover of the fighting a demolition squad reached the "
      u"wall.\u8012\u8012ARES has managed to blow up the dam and put the old research centre back into "
      u"operation. They are now expanding their infrastructure on a massive scale to cement their "
      u"position of power on Gotol and to develop new laser and ion technologies. Attack the unfinished "
      u"base, stop any further expansion and bring the research results into our "
      u"possession.\u8012\u8012Orders: Destroy the ARES headquarters. If ARES owns 2 headquarters, 4 "
      u"power plants and 3 xenite mines or we lose all units and buildings, the mission is lost.",
      0x04,false},
    {75,
      u" Entscheidungsschlacht auf Gotol",
      u"Verteidigen Sie die Hochebene von Gotol!",
      u"Entscheidungsschlacht auf Gotol\u8012Planet: Gotol\u8012Klima: Wüste\u8012\u8012Die alte "
      u"Forschungsstation ist zerstört, aber ARES hat die wichtigsten Unterlagen rechtzeitig "
      u"ausgeflogen und zieht nun seine übrigen Lager auf Gotol zu einem einzigen Schlag "
      u"zusammen.\u8012\u8012Die Entscheidung auf Gotol steht unmittelbar bevor. ARES sammelt alle "
      u"verfügbaren Verbände, um die einzige fruchtbare Hochebene des Planeten zu erstürmen. Sollte es "
      u"ihnen gelingen, dieses Gebiet einzunehmen, ist unser Widerstand auf Gotol gebrochen. Werfen Sie "
      u"alle verbleibenden Reserven in die Schlacht und verteidigen Sie die Hochebene bis zum letzten "
      u"Mann.\u8012\u8012Auftrag: Zerstören Sie das Hauptquartier der ARES. Unsere Verbündeten kämpfen "
      u"an Ihrer Seite. Verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Decisive Battle on Gotol",
      u"Defend the high plain of Gotol!",
      u"Decisive Battle on Gotol\u8012Planet: Gotol\u8012Climate: desert\u8012\u8012The old research "
      u"centre is destroyed, but ARES flew out the most important records in time and is now massing "
      u"its other camps on Gotol for a single blow.\u8012\u8012The decision on Gotol is imminent. ARES "
      u"is gathering all available units to storm the only fertile high plain of the planet. If they "
      u"succeed in taking this area, our resistance on Gotol is broken. Throw all remaining reserves "
      u"into the battle and defend the high plain to the last man.\u8012\u8012Orders: Destroy the ARES "
      u"headquarters. Our allies are fighting at your side. If we lose all units and buildings, the "
      u"mission is lost.",
      0x1c,false},
    {52,
      u" Absturz im Packeis",
      u"Sichern Sie die Absturzstelle und bergen Sie die Flugdaten.",
      u"Absturz im Packeis\u8012Planet: Urdon\u8012Klima: Eiswüste\u8012\u8012Die Schlacht um Gotol hat "
      u"ARES viel gekostet. Neue Rohstoffe suchen sie jetzt dort, wo sie kaum jemand vermutet: auf dem "
      u"Eisplaneten Urdon.\u8012\u8012Unsere Vorhut auf Urdon hat ein Spionageflugzeug der ARES "
      u"abgeschossen, das offenbar die Invasion des Planeten vorbereiten sollte. An der Absturzstelle "
      u"steht bereits eine mobile Radaranlage, die die wertvollen Daten aus dem Wrack überträgt. "
      u"Allerdings hat ein bewaffneter Bergungstrupp der Allianz in der Nähe auf dem Packeis "
      u"aufgesetzt. Halten Sie das Areal, nutzen Sie die lokalen Rohstoffvorkommen und vernichten Sie "
      u"den Suchtrupp.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. Die "
      u"übrigen Lager auf dem Eis sind mit uns befreundet. Verlieren wir alle Einheiten und Gebäude, "
      u"ist die Mission verloren.",
      u" Crash in the Pack Ice",
      u"Secure the crash site and recover the flight data.",
      u"Crash in the Pack Ice\u8012Planet: Urdon\u8012Climate: ice desert\u8012\u8012The battle for "
      u"Gotol has cost ARES dearly. They are now looking for new raw materials where hardly anyone "
      u"would expect them: on the ice planet Urdon.\u8012\u8012Our vanguard on Urdon has shot down an "
      u"ARES spy plane which was apparently meant to prepare the invasion of the planet. A mobile radar "
      u"station is already standing at the crash site, transmitting the valuable data from the wreck. "
      u"However, an armed recovery unit of the Alliance has landed on the pack ice nearby. Hold the "
      u"area, use the local raw material deposits and destroy the search party.\u8012\u8012Orders: "
      u"Destroy all units and buildings of ARES. The other camps on the ice are friendly to us. If we "
      u"lose all units and buildings, the mission is lost.",
      0x3c,true},
    {53,
      u" Angriff auf die Xenitförderung",
      u"Zerschlagen Sie die Xenitförderanlage von ARES.",
      u"Angriff auf die Xenitförderung\u8012Planet: Urdon\u8012Klima: Eiswüste\u8012\u8012Der "
      u"Bergungstrupp ist vernichtet, und die Flugdaten verraten, warum ARES überhaupt auf Urdon ist: "
      u"Sie fördern dort bereits Xenit.\u8012\u8012ARES hat ohne unsere Zustimmung begonnen, die "
      u"reichen Xenitvorkommen auf Urdon auszubeuten. Unsere Angriffswelle hat ihre erste Förderanlage "
      u"bereits schwer getroffen und steht kurz vor der vollständigen Zerstörung der Stellung. Doch nun "
      u"nähert sich ein Entsatzverband der Allianz, um uns zurückzuschlagen. Halten Sie den Druck "
      u"aufrecht, vernichten Sie die Verstärkung und sichern Sie die Xenitfelder für die "
      u"Ilurer.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. Verlieren wir "
      u"alle leichten Geschütztürme, ist die Mission verloren.",
      u" Attack on the Xenite Mines",
      u"Smash the ARES xenite mining plant.",
      u"Attack on the Xenite Mines\u8012Planet: Urdon\u8012Climate: ice desert\u8012\u8012The recovery "
      u"unit is destroyed, and the flight data reveal why ARES is on Urdon at all: they are already "
      u"mining xenite there.\u8012\u8012ARES has begun to exploit the rich xenite deposits on Urdon "
      u"without our consent. Our wave of attack has already hit their first mining plant hard and is "
      u"close to destroying the position completely. But now a relief unit of the Alliance is "
      u"approaching to beat us back. Keep up the pressure, destroy the reinforcements and secure the "
      u"xenite fields for the Ilurians.\u8012\u8012Orders: Destroy all units and buildings of ARES. If "
      u"we lose all light gun turrets, the mission is lost.",
      0x04,true},
    {54,
      u" Das Erwachen im Eis",
      u"Eliminieren Sie die feindlichen Aufklärer im Sektor.",
      u"Das Erwachen im Eis\u8012Planet: Urdon\u8012Klima: Eiswüste\u8012\u8012ARES und die Ilurer "
      u"haben sich um das Xenit von Urdon geschlagen und dabei nicht bemerkt, wer unter dem Eis "
      u"erwacht: wir, die Golrathen.\u8012\u8012Die gewaltigen Detonationen unserer unterirdischen "
      u"Sprengungen haben unsere Rückkehr auf Urdon unweigerlich verraten. Unsere seismischen "
      u"Tarnmaßnahmen sind gescheitert, ARES und die Ilurer haben einen Waffenstillstand geschlossen, "
      u"und ein Aufklärungsverband der ARES rückt bereits auf unsere Position vor, um der Ursache auf "
      u"den Grund zu gehen. Vernichten Sie die Späher, bevor sie Meldung erstatten können, und bereiten "
      u"Sie den Hauptschlag gegen die zerstrittenen Völker vor.\u8012\u8012Auftrag: Vernichten Sie alle "
      u"Einheiten und Gebäude der ARES und ihrer Verbündeten. Verlieren wir alle Einheiten und Gebäude, "
      u"ist die Mission verloren.",
      u" Awakening in the Ice",
      u"Eliminate the enemy scouts in the sector.",
      u"Awakening in the Ice\u8012Planet: Urdon\u8012Climate: ice desert\u8012\u8012ARES and the "
      u"Ilurians fought over the xenite of Urdon and failed to notice who is awakening beneath the ice: "
      u"we, the Golrathians.\u8012\u8012The huge detonations of our underground blasting have "
      u"inevitably betrayed our return to Urdon. Our seismic camouflage has failed, ARES and the "
      u"Ilurians have agreed a ceasefire, and an ARES reconnaissance unit is already advancing on our "
      u"position to get to the bottom of it. Destroy the scouts before they can report, and prepare the "
      u"main blow against the quarrelling peoples.\u8012\u8012Orders: Destroy all units and buildings "
      u"of ARES and its allies. If we lose all units and buildings, the mission is lost.",
      0x08,true},
    {55,
      u" Schlag ins Herz der Allianz",
      u"Zerschlagen Sie die Tritiumförderung auf Avares.",
      u"Schlag ins Herz der Allianz\u8012Planet: Avares\u8012Klima: gemäßigt\u8012\u8012Die Späher auf "
      u"Urdon sind vernichtet. Ihr letzter Funkspruch kam noch durch, doch er wird ARES nicht mehr "
      u"helfen.\u8012\u8012Die Zeit der Rückkehr ist gekommen! Die alte Allianz liegt in Trümmern, und "
      u"die Völker zerfleischen sich gegenseitig - die perfekte Gelegenheit, die Herrschaft über das "
      u"gesamte System an uns zu reißen. Unsere Invasionsstreitmacht ist bereits auf der feindlichen "
      u"Heimatwelt Avares gelandet. Greifen Sie die Lebensader von ARES an, vernichten Sie ihre "
      u"Tritiumförderanlagen und stürzen Sie die Verteidiger ins Chaos.\u8012\u8012Auftrag: Vernichten "
      u"Sie alle Einheiten und Gebäude der ARES und der Ilurer. Erreicht ARES eine Tritiumförderung von "
      u"240 T/T oder verlieren wir alles, ist die Mission verloren.",
      u" Blow to the Heart of the Alliance",
      u"Smash the tritium production on Avares.",
      u"Blow to the Heart of the Alliance\u8012Planet: Avares\u8012Climate: moderate\u8012\u8012The "
      u"scouts on Urdon are destroyed. Their last radio message still got through, but it will no "
      u"longer help ARES.\u8012\u8012The time of return has come! The old Alliance lies in ruins, and "
      u"the peoples are tearing each other apart - the perfect opportunity to seize control of the "
      u"whole system. Our invasion force has already landed on the enemy home world of Avares. Attack "
      u"the lifeline of ARES, destroy their tritium plants and throw the defenders into "
      u"chaos.\u8012\u8012Orders: Destroy all units and buildings of ARES and the Ilurians. If ARES "
      u"reaches a tritium production of 240 T/T or we lose everything, the mission is lost.",
      0x08,true},
    {56,
      u" Invasion auf Avares",
      u"Durchbrechen Sie die Verteidigung und vernichten Sie die Tritiumproduktion.",
      u"Invasion auf Avares\u8012Planet: Avares\u8012Klima: gemäßigt\u8012\u8012Die Späher der ARES "
      u"sind vernichtet, doch die Ilurer konnten von Urdon entkommen und die Allianz "
      u"warnen.\u8012\u8012Die Ilurer haben sich aus Furcht vor unserer Rückkehr wieder mit ARES "
      u"verbündet, doch selbst vereint sind sie unserer militärischen Übermacht nicht gewachsen. Unsere "
      u"Landungstruppen stehen tief auf Avares. Zerschlagen Sie die verbündeten Verteidigungslinien, "
      u"unterbinden Sie die Tritiumförderung der Allianz vollständig und brechen Sie den Widerstand auf "
      u"ihrer Heimatwelt.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. "
      u"Erreicht ARES eine Tritiumförderung von 300 T/T oder verlieren wir alles, ist die Mission "
      u"verloren.",
      u" Invasion of Avares",
      u"Break through the defences and destroy the tritium production.",
      u"Invasion of Avares\u8012Planet: Avares\u8012Climate: moderate\u8012\u8012The ARES scouts are "
      u"destroyed, but the Ilurians managed to escape from Urdon and warn the Alliance.\u8012\u8012Out "
      u"of fear of our return the Ilurians have allied themselves with ARES again, but even united they "
      u"are no match for our military superiority. Our landing troops stand deep in Avares. Smash the "
      u"allied lines of defence, put a complete stop to the tritium production of the Alliance and "
      u"break the resistance on their home world.\u8012\u8012Orders: Destroy all units and buildings of "
      u"ARES. If ARES reaches a tritium production of 300 T/T or we lose everything, the mission is "
      u"lost.",
      0x04,true},
    {57,
      u" Sicherung der Invasionsflotte",
      u"Halten Sie das Tritiumdepot mindestens 30 Minuten lang.",
      u"Sicherung der Invasionsflotte\u8012Planet: Avares\u8012Klima: gemäßigt\u8012\u8012Die Front auf "
      u"Avares ist durchbrochen. Wer von der ARES übrig ist, kämpft jetzt aus dem Verborgenen, während "
      u"unsere Flotte für den nächsten Planeten betankt wird.\u8012\u8012Verrat! Die Ilurer haben "
      u"unseren geheimen Aufmarschplan für die Invasion von Gotol an ARES weitergegeben. Ein kleines "
      u"alliiertes Spezialkommando hat unsere Linien infiltriert und versucht nun, unsere wichtigste "
      u"Tritiumquelle auf Avares zu sprengen, um den Start unserer Flotte zu sabotieren. Weisen Sie "
      u"diese Saboteure in die Schranken und verteidigen Sie die Förderanlagen 30 Minuten lang, bis die "
      u"Invasionsflotte den Orbit verlassen hat.\u8012\u8012Auftrag: Halten Sie 30 Minuten durch oder "
      u"vernichten Sie das Spezialkommando. Verlieren wir alle Tritiumpumpen, ist die Mission verloren.",
      u" Securing the Invasion Fleet",
      u"Hold the tritium depot for at least 30 minutes.",
      u"Securing the Invasion Fleet\u8012Planet: Avares\u8012Climate: moderate\u8012\u8012The front on "
      u"Avares is broken. What is left of ARES now fights from hiding, while our fleet is being fuelled "
      u"for the next planet.\u8012\u8012Treason! The Ilurians have passed on our secret plan for the "
      u"invasion of Gotol to ARES. A small allied special unit has infiltrated our lines and is now "
      u"trying to blow up our most important tritium source on Avares, to sabotage the launch of our "
      u"fleet. Put these saboteurs in their place and defend the plants for 30 minutes, until the "
      u"invasion fleet has left orbit.\u8012\u8012Orders: Hold out for 30 minutes or destroy the "
      u"special unit. If we lose all tritium pumps, the mission is lost.",
      0x04,true},
    {58,
      u" Landung auf Gotol",
      u"Etablieren Sie einen Brückenkopf auf Gotol.",
      u"Landung auf Gotol\u8012Planet: Gotol\u8012Klima: gemäßigt\u8012\u8012Die Flotte ist gestartet, "
      u"aber durch den Verrat der Ilurer kennt ARES unser Ziel und hat seine letzten Verbände "
      u"vorausgeschickt.\u8012\u8012Trotz der schweren Sabotageakte gegen unsere Treibstoffversorgung "
      u"auf Avares hat unsere Invasionsflotte Gotol erreicht. Die Verteidiger sind geschwächt, doch sie "
      u"klammern sich verzweifelt an ihre letzten Sektoren und hoffen auf Unterstützung der übrigen "
      u"Völker. Fressen Sie sich mit Ihren Landungstruppen tief in das Gebiet ein und zerschlagen Sie "
      u"die alliierte Gegenwehr, bevor sich eine geschlossene Front bilden kann.\u8012\u8012Auftrag: "
      u"Vernichten Sie alle Einheiten und Gebäude der ARES und der drei Völker, die ihr beistehen. "
      u"Verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Landing on Gotol",
      u"Establish a bridgehead on Gotol.",
      u"Landing on Gotol\u8012Planet: Gotol\u8012Climate: moderate\u8012\u8012The fleet has launched, "
      u"but thanks to the treason of the Ilurians ARES knows our destination and has sent its last "
      u"units ahead.\u8012\u8012Despite the heavy sabotage of our fuel supply on Avares our invasion "
      u"fleet has reached Gotol. The defenders are weakened, but they are clinging desperately to their "
      u"last sectors and hoping for support from the other peoples. Dig your landing troops deep into "
      u"the area and smash the allied resistance before a closed front can form.\u8012\u8012Orders: "
      u"Destroy all units and buildings of ARES and the three peoples standing by it. If we lose all "
      u"units and buildings, the mission is lost.",
      0x20,true},
    {59,
      u" Übermacht auf Gotol",
      u"Überrennen Sie den letzten Widerstandssektor auf Gotol.",
      u"Übermacht auf Gotol\u8012Planet: Gotol\u8012Klima: gemäßigt\u8012\u8012ARES hat Avares "
      u"aufgegeben. Ihre letzten Truppen sind nach Gotol geflohen, wo ihnen die übrigen Völker Schutz "
      u"gewähren.\u8012\u8012Da unsere Treibstoffversorgung auf Avares unbeschadet geblieben ist, steht "
      u"uns für die Invasion von Gotol unsere volle militärische Schlagkraft zur Verfügung. Die Chancen "
      u"der ARES, diesen Planeten zu halten, gehen gegen null. Entfesseln Sie ein unerbittliches "
      u"Trommelfeuer, überrennen Sie ihre Verteidigungsstellungen und treiben Sie die Verteidiger vor "
      u"sich her.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES und der drei "
      u"Völker, die ihr beistehen. Verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Superior Force on Gotol",
      u"Overrun the last sector of resistance on Gotol.",
      u"Superior Force on Gotol\u8012Planet: Gotol\u8012Climate: moderate\u8012\u8012ARES has given up "
      u"Avares. Its last troops have fled to Gotol, where the other peoples are giving them "
      u"shelter.\u8012\u8012As our fuel supply on Avares has remained unharmed, our full military power "
      u"is at our disposal for the invasion of Gotol. The chances of ARES holding this planet are close "
      u"to zero. Unleash a merciless drumfire, overrun their defensive positions and drive the "
      u"defenders before you.\u8012\u8012Orders: Destroy all units and buildings of ARES and the three "
      u"peoples standing by it. If we lose all units and buildings, the mission is lost.",
      0x20,true},
    {60,
      u" Vernichtung der Evakuierungsflotte",
      u"Zerstören Sie die letzte Radaranlage der Allianz innerhalb von 30 Minuten.",
      u"Vernichtung der Evakuierungsflotte\u8012Planet: Gotol\u8012Klima: gemäßigt\u8012\u8012Der "
      u"Sektor ist gefallen, doch einem Teil der ARES ist im Trommelfeuer der Ausbruch "
      u"gelungen.\u8012\u8012Unser Vormarsch auf Gotol ist nicht mehr aufzuhalten. Die letzten "
      u"geschlagenen Verbände der ARES haben sich in einen einzigen Sektor zurückgezogen und versuchen, "
      u"ihre Truppen über Transportschiffe im Orbit zu evakuieren. Das gesamte Manöver hängt an einer "
      u"einzigen verbliebenen Radaranlage. Starten Sie einen Großangriff und vernichten Sie diese "
      u"Stellung innerhalb von 30 Minuten, um den feindlichen Truppen jeden Fluchtweg "
      u"abzuschneiden.\u8012\u8012Auftrag: Zerstören Sie die Radaranlage. Laufen die 30 Minuten ab oder "
      u"verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Destruction of the Evacuation Fleet",
      u"Destroy the last radar station of the Alliance within 30 minutes.",
      u"Destruction of the Evacuation Fleet\u8012Planet: Gotol\u8012Climate: moderate\u8012\u8012The "
      u"sector has fallen, but part of ARES managed to break out during the drumfire.\u8012\u8012Our "
      u"advance on Gotol can no longer be stopped. The last beaten units of ARES have withdrawn into a "
      u"single sector and are trying to evacuate their troops by transport ships in orbit. The whole "
      u"manoeuvre depends on one single remaining radar station. Launch a major attack and destroy this "
      u"position within 30 minutes to cut off every escape route.\u8012\u8012Orders: Destroy the radar "
      u"station. If the 30 minutes run out or we lose all units and buildings, the mission is lost.",
      0x04,true},
    {62,
      u" Verteidigung der Heimatwelt",
      u"Halten Sie den Außenposten auf Golkarath.",
      u"Verteidigung der Heimatwelt\u8012Planet: Golkarath\u8012Klima: vulkanisch\u8012\u8012Gotol "
      u"gehört uns. Einige Transportschiffe der ARES waren jedoch schon im Orbit, bevor ihr Radar fiel. "
      u"Statt zu fliehen, haben sie Kurs auf unsere Heimat genommen, während unsere Flotten weit "
      u"entfernt kämpfen.\u8012\u8012Die Allianz wagt einen verzweifelten Gegenangriff auf unsere "
      u"Heimatwelt Golkarath! Ein erstes Landungskorps der ARES ist bereits niedergegangen und rückt "
      u"auf unseren vorgeschobenen Außenposten vor, um eine Schneise für ihre Hauptstreitmacht zu "
      u"schlagen. Unsere Scanner melden zudem schwere Meteoriteneinschläge im Zielgebiet. Nutzen Sie "
      u"die Befestigungen des Außenpostens und werfen Sie die Eindringlinge zurück in die "
      u"Lavafelder.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. Verlieren "
      u"wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Defence of the Home World",
      u"Hold the outpost on Golkarath.",
      u"Defence of the Home World\u8012Planet: Golkarath\u8012Climate: volcanic\u8012\u8012Gotol is "
      u"ours. Some ARES transport ships, however, were already in orbit before their radar fell. "
      u"Instead of fleeing they have set course for our home, while our fleets are fighting far "
      u"away.\u8012\u8012The Alliance is risking a desperate counter-attack on our home world of "
      u"Golkarath! A first ARES landing corps has already come down and is advancing on our forward "
      u"outpost to clear a path for their main force. Our scanners also report heavy meteorite impacts "
      u"in the target area. Use the fortifications of the outpost and throw the intruders back into the "
      u"lava fields.\u8012\u8012Orders: Destroy all units and buildings of ARES. If we lose all units "
      u"and buildings, the mission is lost.",
      0x04,true},
    {63,
      u" Abwehrschlacht auf Golkarath",
      u"Stoppen Sie die alliierten Pioniere.",
      u"Abwehrschlacht auf Golkarath\u8012Planet: Golkarath\u8012Klima: vulkanisch\u8012\u8012Das erste "
      u"Landungskorps ist am Außenposten zerbrochen. Es hat unsere Garnisonen aber lange genug "
      u"gebunden, um der Hauptstreitmacht an anderer Stelle die Landung zu "
      u"ermöglichen.\u8012\u8012Obwohl unsere Flotten im gesamten Sonnensystem Planet um Planet "
      u"erobern, ist es der ARES gelungen, auf Golkarath Fuß zu fassen. Ihre Pioniere und schweren "
      u"Verbände rücken nun auf unsere Hauptverteidigungslinie vor, um die Marschroute zu säubern. "
      u"Mobilisieren Sie Ihre Garnisonen und bereiten Sie den Angreifern einen verheerenden "
      u"Empfang.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. Verlieren wir "
      u"alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Defensive Battle on Golkarath",
      u"Stop the allied engineers.",
      u"Defensive Battle on Golkarath\u8012Planet: Golkarath\u8012Climate: volcanic\u8012\u8012The "
      u"first landing corps broke at the outpost. But it tied down our garrisons long enough for the "
      u"main force to land elsewhere.\u8012\u8012Although our fleets are conquering planet after planet "
      u"throughout the solar system, ARES has managed to gain a foothold on Golkarath. Their engineers "
      u"and heavy units are now advancing on our main line of defence to clear the route of march. "
      u"Mobilise your garrisons and give the attackers a devastating reception.\u8012\u8012Orders: "
      u"Destroy all units and buildings of ARES. If we lose all units and buildings, the mission is "
      u"lost.",
      0x04,true},
    {64,
      u" Taktische Falle auf Golkarath",
      u"Locken Sie die Angreifer ins Kreuzfeuer.",
      u"Taktische Falle auf Golkarath\u8012Planet: Golkarath\u8012Klima: vulkanisch\u8012\u8012Sie "
      u"haben ihre Pioniere aufgerieben, doch über den Landekopf der ARES rollen ständig neue Truppen "
      u"nach. Diesmal halten wir sie nicht auf, diesmal lassen wir sie kommen.\u8012\u8012Die "
      u"feindlichen Verbände dringen tiefer in unser Territorium vor, doch sie bewegen sich auf unserem "
      u"eigenen Boden. Unsere Kommandozentrale hat bereits mehrere strategische Hubbrücken aktiviert, "
      u"während der steigende Magmapegel die Bewegungsfreiheit der Angreifer massiv einschränkt. Nutzen "
      u"Sie das veränderte Terrain, manövrieren Sie die alliierten Truppen in ein tödliches Kreuzfeuer "
      u"und reiben Sie ihre Vorhut auf.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude "
      u"der ARES. Verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Tactical Trap on Golkarath",
      u"Lure the attackers into the crossfire.",
      u"Tactical Trap on Golkarath\u8012Planet: Golkarath\u8012Climate: volcanic\u8012\u8012You wiped "
      u"out their engineers, but new troops keep rolling in through the ARES landing zone. This time we "
      u"will not stop them, this time we let them come.\u8012\u8012The enemy units are pushing deeper "
      u"into our territory, but they are moving on our own ground. Our command centre has already "
      u"activated several strategic lift bridges, while the rising magma level severely restricts the "
      u"attackers' freedom of movement. Use the changed terrain, manoeuvre the allied troops into a "
      u"deadly crossfire and wipe out their vanguard.\u8012\u8012Orders: Destroy all units and "
      u"buildings of ARES. If we lose all units and buildings, the mission is lost.",
      0x04,true},
    {76,
      u" Schutz des energetischen Herzens",
      u"Verteidigen Sie die Haupttritiumförderung auf Golkarath.",
      u"Schutz des energetischen Herzens\u8012Planet: Golkarath\u8012Klima: vulkanisch\u8012\u8012Die "
      u"Vorhut ist im Kreuzfeuer vergangen. Ein zweiter Verband hat die Falle jedoch umgangen und ist "
      u"im Schatten der Schlacht weitermarschiert.\u8012\u8012Nach dem Fall von Thorgon kämpft ARES mit "
      u"dem Mut der Verzweiflung. Es ist ihnen gelungen, bis vor die Tore unserer "
      u"Haupttritiumversorgung auf Golkarath vorzustoßen. Fällt diese Anlage, kommt unsere gesamte "
      u"Kriegsmaschinerie zum Erliegen. Riegeln Sie das energetische Herz unseres Imperiums ab und "
      u"vernichten Sie jeden Angreifer, der sich den Förderanlagen nähert.\u8012\u8012Auftrag: "
      u"Vernichten Sie alle Einheiten und Gebäude der ARES. Steht unsere Tritiumförderung still, ist "
      u"die Mission verloren.",
      u" Protecting the Energetic Heart",
      u"Defend the main tritium production on Golkarath.",
      u"Protecting the Energetic Heart\u8012Planet: Golkarath\u8012Climate: volcanic\u8012\u8012The "
      u"vanguard perished in the crossfire. But a second unit avoided the trap and marched on in the "
      u"shadow of the battle.\u8012\u8012After the fall of Thorgon ARES is fighting with the courage of "
      u"despair. They have managed to push forward to the gates of our main tritium supply on "
      u"Golkarath. If this plant falls, our entire war machine will grind to a halt. Seal off the "
      u"energetic heart of our empire and destroy every attacker who comes near the "
      u"plants.\u8012\u8012Orders: Destroy all units and buildings of ARES. If our tritium production "
      u"comes to a stop, the mission is lost.",
      0x04,true},
    {77,
      u" Verteidigung der Schwerindustrie",
      u"Halten Sie den Hauptindustriekomplex gegen das Spezialkommando.",
      u"Verteidigung der Schwerindustrie\u8012Planet: Golkarath\u8012Klima: vulkanisch\u8012\u8012Sie "
      u"haben den Angriff auf die Förderanlagen zurückgeschlagen, doch die Schäden sind so schwer, dass "
      u"die meisten Pumpen stillstehen.\u8012\u8012Der Ausfall unserer Tritiumindustrie hat unseren "
      u"Nachschub empfindlich getroffen, und nun hat der Feind auch noch den Gebirgspass zu unserem "
      u"Hauptindustriekomplex freigekämpft. Ein alliiertes Spezialkommando rückt bereits vor, um unsere "
      u"Waffenschmieden endgültig auszulöschen. Sammeln Sie alle verfügbaren Einheiten um den Komplex "
      u"und verhindern Sie die Zerstörung unserer Industrieanlagen.\u8012\u8012Auftrag: Vernichten Sie "
      u"alle Einheiten und Gebäude der ARES. Verlieren wir alle Gebäude, ist die Mission verloren.",
      u" Defence of the Heavy Industry",
      u"Hold the main industrial complex against the special unit.",
      u"Defence of the Heavy Industry\u8012Planet: Golkarath\u8012Climate: volcanic\u8012\u8012You beat "
      u"back the attack on the plants, but the damage is so severe that most of the pumps are standing "
      u"still.\u8012\u8012The failure of our tritium industry has hit our supplies hard, and now the "
      u"enemy has also fought its way through the mountain pass to our main industrial complex. An "
      u"allied special unit is already advancing to wipe out our arms factories for good. Gather all "
      u"available units around the complex and prevent the destruction of our industrial "
      u"plants.\u8012\u8012Orders: Destroy all units and buildings of ARES. If we lose all buildings, "
      u"the mission is lost.",
      0x04,true},
    {65,
      u" Letztes Gefecht um das Hauptquartier",
      u"Verteidigen Sie das militärische Hauptquartier des Imperiums.",
      u"Letztes Gefecht um das Hauptquartier\u8012Planet: Golkarath\u8012Klima: "
      u"vulkanisch\u8012\u8012Das Spezialkommando ist vernichtet, aber seine Sprengladungen waren schon "
      u"gelegt. Was in den Waffenschmieden noch stand, ist in der Nacht in die Luft "
      u"geflogen.\u8012\u8012Unsere Schwerindustrie liegt in Trümmern, und die Allianz steht direkt vor "
      u"den Toren unseres militärischen Hauptquartiers - der letzten und am stärksten befestigten "
      u"Bastion auf Golkarath. Dies ist die alles entscheidende Schlacht um die Zukunft unseres Volkes. "
      u"Entfesseln Sie die gesamte verbleibende Feuerkraft des Imperiums und zerschlagen Sie die finale "
      u"Offensive der ARES!\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. "
      u"Verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Last Stand at the Headquarters",
      u"Defend the military headquarters of the empire.",
      u"Last Stand at the Headquarters\u8012Planet: Golkarath\u8012Climate: volcanic\u8012\u8012The "
      u"special unit is destroyed, but its explosive charges had already been laid. Whatever still "
      u"stood in the arms factories blew up during the night.\u8012\u8012Our heavy industry lies in "
      u"ruins, and the Alliance stands right at the gates of our military headquarters - the last and "
      u"most strongly fortified bastion on Golkarath. This is the decisive battle for the future of our "
      u"people. Unleash all the remaining firepower of the empire and smash the final ARES "
      u"offensive!\u8012\u8012Orders: Destroy all units and buildings of ARES. If we lose all units and "
      u"buildings, the mission is lost.",
      0x04,true}
};

std::u16string s_campaignNimm2German = u"Die Verteidigung von Kyrrdon";
std::u16string s_campaignNimm2English = u"The Defence of Kyrrdon";
std::u16string s_campaignInvasionGerman = u"Der Widerstand gegen die Invasion";
std::u16string s_campaignInvasionEnglish = u"The Resistance to the Invasion";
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
  const EnemySideMission *mission = FindMission(titleIndex);
  return (mission != nullptr) && (faction < 8) && ((mission->factions & (1u << faction)) != 0);
}

uint32_t EnemySideTexts_Faction(uint32_t titleIndex)
{
  for (uint32_t faction = 1; faction < 8; faction++) {
    if (EnemySideTexts_Has(titleIndex,faction)) {
      return faction;
    }
  }
  return 0;
}

bool EnemySideTexts_ShortIsObjective(uint32_t titleIndex,uint32_t faction)
{
  return EnemySideTexts_Has(titleIndex,faction) && FindMission(titleIndex)->shortIsObjective;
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
  if ((titleIndex >= NIMM2_TITLE_FIRST) && (titleIndex <= NIMM2_TITLE_LAST)) {
    return TEXT_ID_ENEMY_SIDE_CAMPAIGN_NIMM2;
  }
  if ((titleIndex >= LUKE_TITLE_FIRST) && (titleIndex <= LUKE_TITLE_LAST)) {
    return TEXT_ID_ENEMY_SIDE_CAMPAIGN_LUKE;
  }
  return TEXT_ID_ENEMY_SIDE_CAMPAIGN_INVASION;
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
  if (resourceId == TEXT_ID_ENEMY_SIDE_CAMPAIGN_INVASION) {
    *outText = Units(TextResource_ProjectTextsAreGerman() ? s_campaignInvasionGerman : s_campaignInvasionEnglish);
    return true;
  }
  if (resourceId < TEXT_ID_LEVEL_DESCRIPTION_BASE) {
    return false;
  }
  const uint32_t offset = (uint32_t)resourceId - (uint32_t)TEXT_ID_LEVEL_DESCRIPTION_BASE;
  const uint32_t line = offset % (uint32_t)TEXT_ID_LEVEL_DESCRIPTION_STRIDE;
  const bool isShort = line <= LONG_TEXT_LINE;
  const uint32_t faction = isShort ? line : line - LONG_TEXT_LINE;
  EnemySideMission *mission = FindMission(offset / (uint32_t)TEXT_ID_LEVEL_DESCRIPTION_STRIDE);
  if ((mission == nullptr) || (faction >= 8) || ((mission->factions & (1u << faction)) == 0)) {
    return false;
  }
  const bool german = TextResource_ProjectTextsAreGerman();
  if (isShort) {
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
