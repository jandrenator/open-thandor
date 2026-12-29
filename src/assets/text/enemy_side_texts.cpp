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
      u"Verteidigung der Inselketten\u8012Planet: Thorgon\u8012Klima: gemäßigt\u8012Volk: "
      u"Thoraner\u8012\u8012Thorgon ist die Heimat der Thoraner, und so soll es bleiben. Doch die "
      u"Allianz von Avares (ARES) spricht von \"Befreiung\" und meint unseren Raumhafen: Von hier aus "
      u"will sie ihren Feldzug gegen alle freien Völker führen.\u8012\u8012Die ersten Landungskorps "
      u"sind auf den verstreuten Inseln vor der Küste niedergegangen und errichten Brückenköpfe. "
      u"Mobilisieren Sie Ihre Garnison, rüsten Sie Ihre Fahrzeuge auf und zerschlagen Sie den "
      u"Brückenkopf in Ihrem Abschnitt, bevor ARES ihn ausbauen kann.\u8012\u8012Auftrag: Vernichten "
      u"Sie alle Einheiten und Gebäude der ARES. Verlieren wir alle Einheiten und Gebäude, ist die "
      u"Mission verloren.",
      u" Defence of the Islands",
      u"Hold the islands and smash the landing corps.",
      u"Defence of the Islands\u8012Planet: Thorgon\u8012Climate: moderate\u8012People: "
      u"Thoranians\u8012\u8012Thorgon is the home of the Thoranians, and so it shall remain. But the "
      u"Alliance of Avares (ARES) speaks of \"liberation\" and means our spaceport: from here it wants "
      u"to wage its campaign against all free peoples.\u8012\u8012The first landing corps have come "
      u"down on the scattered islands off the coast and are setting up bridgeheads. Mobilise your "
      u"garrison, build up your vehicles and smash the bridgehead in your sector before ARES can expand "
      u"it.\u8012\u8012Orders: Destroy all units and buildings of ARES. If we lose all units and "
      u"buildings, the mission is lost.",
      0x04,true},
    {21,
      u" Sperre im Canyon",
      u"Sperren Sie den Canyon für den Nachschub der ARES.",
      u"Sperre im Canyon\u8012Planet: Thorgon\u8012Klima: gemäßigt\u8012Volk: Thoraner\u8012\u8012Der "
      u"Brückenkopf in Ihrem Abschnitt ist zerschlagen. Auf den Nachbarinseln konnte ARES sich jedoch "
      u"festsetzen, und von dort bringt ihre Flotte nun Material für den Sturm auf den Raumhafen an "
      u"Land.\u8012\u8012Für diesen Nachschub gibt es nur einen brauchbaren Weg: den Canyon. ARES hat "
      u"dort ein Lager errichtet, um die Route zu sichern. Unser Stützpunkt liegt ganz in der Nähe, und "
      u"aus Ihrer neuen Panzerfabrik rollen bald die ersten schweren Fahrzeuge. Überfallen Sie das "
      u"Lager und schneiden Sie die Angreifer von ihrer Versorgung ab.\u8012\u8012Auftrag: Vernichten "
      u"Sie alle Einheiten und Gebäude der ARES. Verlieren wir alle Einheiten und Gebäude, ist die "
      u"Mission verloren.",
      u" Canyon Blockade",
      u"Close the canyon to the ARES supplies.",
      u"Canyon Blockade\u8012Planet: Thorgon\u8012Climate: moderate\u8012People: "
      u"Thoranians\u8012\u8012The bridgehead in your sector is smashed. On the neighbouring islands, "
      u"however, ARES was able to dig in, and from there its fleet is now bringing ashore material for "
      u"the assault on the spaceport.\u8012\u8012There is only one usable route for these supplies: the "
      u"canyon. ARES has set up a camp there to secure it. Our base is close by, and the first heavy "
      u"vehicles will soon roll out of your new tank factory. Raid the camp and cut the attackers off "
      u"from their supplies.\u8012\u8012Orders: Destroy all units and buildings of ARES. If we lose all "
      u"units and buildings, the mission is lost.",
      0x04,true},
    {51,
      u" Verteidigung des Raumhafens",
      u"Halten Sie die letzte Militärbastion vor dem Raumhafen.",
      u"Verteidigung des Raumhafens\u8012Planet: Thorgon\u8012Klima: gemäßigt\u8012Volk: "
      u"Thoraner\u8012\u8012Der Canyon ist gesperrt, und ohne Nachschub läuft ARES die Zeit davon. "
      u"Darum setzt sie jetzt alles auf eine Karte und führt ihre letzten Reserven auf dem Luftweg "
      u"heran.\u8012\u8012Ihr Ziel ist unsere schwer befestigte Militärbasis auf der Anhöhe, die letzte "
      u"Bastion vor dem Raumhafen. Fällt sie, fällt ganz Thorgon. Hält sie, muss ARES den Planeten "
      u"räumen. Bauen Sie Ihre Verteidigungslinien aus, setzen Sie Panzer und Flugabwehr geschickt ein "
      u"und schlagen Sie den Hauptangriff zurück.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und "
      u"Gebäude der ARES. Verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Defence of the Spaceport",
      u"Hold the last military bastion before the spaceport.",
      u"Defence of the Spaceport\u8012Planet: Thorgon\u8012Climate: moderate\u8012People: "
      u"Thoranians\u8012\u8012The canyon is closed, and without supplies time is running out for ARES. "
      u"It is therefore staking everything on one card and bringing in its last reserves by "
      u"air.\u8012\u8012Their target is our heavily fortified military base on the hill, the last "
      u"bastion before the spaceport. If it falls, all of Thorgon falls. If it holds, ARES must leave "
      u"the planet. Extend your lines of defence, make good use of tanks and anti-aircraft positions "
      u"and beat back the main attack.\u8012\u8012Orders: Destroy all units and buildings of ARES. If "
      u"we lose all units and buildings, the mission is lost.",
      0x04,true},
    {70,
      u" Erster Konflikt auf Gotol",
      u"Vertreiben Sie ARES aus dem Landungssektor.",
      u"Erster Konflikt auf Gotol\u8012Planet: Gotol\u8012Klima: Wüste\u8012Volk: Albor und "
      u"Devoken\u8012\u8012Die Thoraner haben ihre Heimat verteidigt: ARES musste Thorgon verlassen. "
      u"Doch wer dort scheitert, sucht sich ein anderes Ziel. Nun will ARES auf dem Wüstenplaneten "
      u"Gotol Fuß fassen.\u8012\u8012Gotol aber ist nicht herrenlos. Hier leben wir, die Albor und die "
      u"Devoken, und niemand hat uns gefragt. ARES ist mitten zwischen unseren Lagern gelandet und hat "
      u"ein Basislager errichtet, als gehöre ihr der Planet bereits. Um Wasser und Tritium haben unsere "
      u"Völker oft gestritten. Diesen Eindringling werfen wir gemeinsam hinaus.\u8012\u8012Auftrag: "
      u"Zerstören Sie das Hauptquartier der ARES. Verliert eines unserer beiden Völker alle Einheiten "
      u"und Gebäude, ist die Mission verloren.",
      u" First Conflict on Gotol",
      u"Drive ARES out of the landing sector.",
      u"First Conflict on Gotol\u8012Planet: Gotol\u8012Climate: desert\u8012People: Albor and "
      u"Devoken\u8012\u8012The Thoranians have defended their home: ARES had to leave Thorgon. But "
      u"whoever fails there looks for another target. Now ARES wants to gain a foothold on the desert "
      u"planet Gotol.\u8012\u8012Gotol, however, is not without owners. We live here, the Albor and the "
      u"Devoken, and nobody has asked us. ARES has landed right between our camps and set up a base "
      u"camp as if the planet already belonged to it. Our peoples have often quarrelled over water and "
      u"tritium. This intruder we will throw out together.\u8012\u8012Orders: Destroy the ARES "
      u"headquarters. If either of our two peoples loses all units and buildings, the mission is lost.",
      0x0c,false},
    {71,
      u" Gelbes Tritium",
      u"Verteidigen Sie die eroberten Tritiumpumpen im Süden.",
      u"Gelbes Tritium\u8012Planet: Gotol\u8012Klima: Wüste\u8012Volk: Albor und Devoken\u8012\u8012Das "
      u"Basislager im Landungssektor ist zerstört. Doch ARES hatte längst weitere Truppen auf Gotol "
      u"abgesetzt und still und leise begonnen, unser Tritium zu fördern.\u8012\u8012Damit ist Schluss: "
      u"Die Albor haben die Pumpen der ARES im Süden erobert, und die Devoken halten ihnen den Rücken "
      u"frei. Ohne Treibstoff steht jede Armee in der Wüste still, und das weiß auch ARES. Sie wird um "
      u"jede Pumpe kämpfen. Halten Sie die Förderanlagen und zerschlagen Sie den "
      u"Gegenangriff.\u8012\u8012Auftrag: Zerstören Sie das Hauptquartier der ARES. Erreicht ARES eine "
      u"Tritiumförderung von 260 T/T oder verlieren wir alle Einheiten und Gebäude, ist die Mission "
      u"verloren.",
      u" Yellow Tritium",
      u"Defend the captured tritium pumps in the south.",
      u"Yellow Tritium\u8012Planet: Gotol\u8012Climate: desert\u8012People: Albor and "
      u"Devoken\u8012\u8012The base camp in the landing sector is destroyed. But ARES had long since "
      u"landed more troops on Gotol and quietly begun to pump our tritium.\u8012\u8012That is over now: "
      u"the Albor have captured the ARES pumps in the south, and the Devoken are covering their backs. "
      u"Without fuel every army grinds to a halt in the desert, and ARES knows it too. It will fight "
      u"for every pump. Hold the plants and smash the counter-attack.\u8012\u8012Orders: Destroy the "
      u"ARES headquarters. If ARES reaches a tritium production of 260 T/T or we lose all units and "
      u"buildings, the mission is lost.",
      0x0c,false},
    {72,
      u" Rotes Tritium",
      u"Verteidigen Sie die eroberten Tritiumpumpen im Westen.",
      u"Rotes Tritium\u8012Planet: Gotol\u8012Klima: Wüste\u8012Volk: Albor und Devoken\u8012\u8012Das "
      u"Basislager im Landungssektor ist zerstört. Doch ARES hatte längst weitere Truppen auf Gotol "
      u"abgesetzt und still und leise begonnen, unser Tritium zu fördern.\u8012\u8012Damit ist Schluss: "
      u"Die Devoken haben die Pumpen der ARES im Westen erobert, und die Albor halten ihnen den Rücken "
      u"frei. ARES leidet bereits unter akutem Treibstoffmangel und wird alles daransetzen, die Anlagen "
      u"zurückzuerobern. Befestigen Sie den Westsektor und wehren Sie jeden Angriff "
      u"ab.\u8012\u8012Auftrag: Zerstören Sie das Hauptquartier der ARES. Erreicht ARES eine "
      u"Tritiumförderung von 260 T/T oder verlieren wir alle Einheiten und Gebäude, ist die Mission "
      u"verloren.",
      u" Red Tritium",
      u"Defend the captured tritium pumps in the west.",
      u"Red Tritium\u8012Planet: Gotol\u8012Climate: desert\u8012People: Albor and "
      u"Devoken\u8012\u8012The base camp in the landing sector is destroyed. But ARES had long since "
      u"landed more troops on Gotol and quietly begun to pump our tritium.\u8012\u8012That is over now: "
      u"the Devoken have captured the ARES pumps in the west, and the Albor are covering their backs. "
      u"ARES is already suffering from an acute lack of fuel and will do everything to recapture the "
      u"plants. Fortify the west sector and beat off every attack.\u8012\u8012Orders: Destroy the ARES "
      u"headquarters. If ARES reaches a tritium production of 260 T/T or we lose all units and "
      u"buildings, the mission is lost.",
      0x0c,false},
    {73,
      u" Wächter des Staudamms",
      u"Verteidigen Sie das Gebiet um den Staudamm.",
      u"Wächter des Staudamms\u8012Planet: Gotol\u8012Klima: Wüste\u8012Volk: Urdoner\u8012\u8012Aus "
      u"dem Tritiumgebiet der Albor und Devoken wurde ARES vertrieben. Nun zieht sie weiter in den "
      u"einzigen Teil Gotols, der bisher Frieden hatte: in unser Land.\u8012\u8012Wir Urdoner haben uns "
      u"aus dem Krieg herausgehalten. Wir hüten den großen Staudamm, denn sein Wasser macht aus Wüste "
      u"fruchtbares Land. ARES aber will ihn sprengen: Auf dem Grund des Stausees liegt eine "
      u"Forschungsbasis aus den alten Tagen der Allianz, und dafür würde sie unsere Heimat überfluten. "
      u"Jetzt müssen auch wir kämpfen. Sichern Sie das Gebiet um den Staudamm und stoppen Sie die "
      u"feindlichen Pioniere.\u8012\u8012Auftrag: Zerstören Sie das Hauptquartier der ARES. Verlieren "
      u"wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Guardians of the Dam",
      u"Defend the area around the dam.",
      u"Guardians of the Dam\u8012Planet: Gotol\u8012Climate: desert\u8012People: "
      u"Urdonians\u8012\u8012ARES has been driven out of the tritium fields of the Albor and Devoken. "
      u"Now it is moving on into the only part of Gotol that has known peace so far: our "
      u"land.\u8012\u8012We Urdonians have kept out of the war. We guard the great dam, for its water "
      u"turns desert into fertile land. But ARES wants to blow it up: at the bottom of the reservoir "
      u"lies a research base from the old days of the Alliance, and for that it would flood our home. "
      u"Now we too must fight. Secure the area around the dam and stop the enemy "
      u"engineers.\u8012\u8012Orders: Destroy the ARES headquarters. If we lose all units and "
      u"buildings, the mission is lost.",
      0x04,false},
    {74,
      u" Das Erbe im Stausee",
      u"Verhindern Sie den Ausbau der alten Forschungsbasis.",
      u"Das Erbe im Stausee\u8012Planet: Gotol\u8012Klima: Wüste\u8012Volk: Urdoner\u8012\u8012Am "
      u"Staudamm haben Sie ARES geschlagen, doch im Schutz der Kämpfe kam ein Sprengkommando bis an die "
      u"Mauer. Der Damm ist gebrochen, das Wasser fort, und unsere Felder vertrocknen.\u8012\u8012Auf "
      u"dem Grund des leeren Stausees hat ARES die alte Forschungsstation wieder in Betrieb genommen "
      u"und arbeitet dort an Laser- und Ionenwaffen. Noch ist die Basis klein. Wird sie zur Festung "
      u"ausgebaut, ist kein Volk auf Gotol mehr sicher. Greifen Sie an, solange wir Urdoner in der "
      u"Überzahl sind, und lassen Sie von der Station nichts übrig.\u8012\u8012Auftrag: Zerstören Sie "
      u"das Hauptquartier der ARES. Besitzt ARES 2 Hauptquartiere, 4 Kraftwerke und 3 Xenitminen oder "
      u"verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" The Legacy in the Reservoir",
      u"Prevent the expansion of the old research base.",
      u"The Legacy in the Reservoir\u8012Planet: Gotol\u8012Climate: desert\u8012People: "
      u"Urdonians\u8012\u8012You defeated ARES at the dam, but under cover of the fighting a demolition "
      u"squad reached the wall. The dam is broken, the water is gone, and our fields are drying "
      u"out.\u8012\u8012At the bottom of the empty reservoir ARES has put the old research centre back "
      u"into operation and is working on laser and ion weapons there. The base is still small. If it is "
      u"expanded into a fortress, no people on Gotol will be safe any more. Attack while we Urdonians "
      u"outnumber them, and leave nothing of the station standing.\u8012\u8012Orders: Destroy the ARES "
      u"headquarters. If ARES owns 2 headquarters, 4 power plants and 3 xenite mines or we lose all "
      u"units and buildings, the mission is lost.",
      0x04,false},
    {75,
      u" Der Bund von Gotol",
      u"Verteidigen Sie gemeinsam die Hochebene von Gotol!",
      u"Der Bund von Gotol\u8012Planet: Gotol\u8012Klima: Wüste\u8012Volk: Albor, Devoken und "
      u"Urdoner\u8012\u8012Die alte Forschungsstation ist zerstört, aber ARES hat die Pläne der neuen "
      u"Waffen rechtzeitig ausgeflogen. Mit ihnen sammelt sie nun alle verbliebenen Verbände zu einem "
      u"letzten Vorstoß: gegen die einzige fruchtbare Hochebene des Planeten.\u8012\u8012Kein Volk "
      u"könnte sie allein aufhalten. Darum haben Albor, Devoken und Urdoner ihren alten Streit begraben "
      u"und den Bund von Gotol geschlossen. Zum ersten Mal kämpfen alle drei Völker Seite an Seite. Wer "
      u"die Hochebene hält, dem gehört Gotol. Werfen Sie alle Reserven in die Schlacht und beenden Sie "
      u"den Feldzug der ARES!\u8012\u8012Auftrag: Zerstören Sie das Hauptquartier der ARES. Ihre "
      u"Verbündeten kämpfen an Ihrer Seite. Verlieren alle drei Völker sämtliche Einheiten und Gebäude, "
      u"ist die Mission verloren.",
      u" The League of Gotol",
      u"Defend the high plain of Gotol together!",
      u"The League of Gotol\u8012Planet: Gotol\u8012Climate: desert\u8012People: Albor, Devoken and "
      u"Urdonians\u8012\u8012The old research centre is destroyed, but ARES flew out the plans of the "
      u"new weapons in time. With them it is now gathering all its remaining units for one last push: "
      u"against the only fertile high plain of the planet.\u8012\u8012No people could stop them alone. "
      u"So the Albor, Devoken and Urdonians have buried their old quarrel and formed the League of "
      u"Gotol. For the first time all three peoples are fighting side by side. Whoever holds the high "
      u"plain owns Gotol. Throw all reserves into the battle and end the ARES "
      u"campaign!\u8012\u8012Orders: Destroy the ARES headquarters. Your allies are fighting at your "
      u"side. If all three peoples lose every unit and building, the mission is lost.",
      0x1c,false},
    {52,
      u" Absturz im Packeis",
      u"Sichern Sie die Absturzstelle und vernichten Sie den Bergungstrupp.",
      u"Absturz im Packeis\u8012Planet: Urdon\u8012Klima: Eiswüste\u8012Volk: Thoraner, Devoken und "
      u"Ilurer\u8012\u8012Auf Gotol ist ARES am Bund der drei Völker gescheitert. Rohstoffe sucht sie "
      u"jetzt dort, wo es kaum jemand vermutet: auf dem Eisplaneten Urdon. Hier haben Thoraner, Devoken "
      u"und Ilurer ihre Lager, und alle drei wissen inzwischen, was eine Landung der ARES "
      u"bedeutet.\u8012\u8012Über dem Packeis ist ein Spionageflugzeug der ARES abgestürzt. An der "
      u"Absturzstelle steht ein Radar, das keinem unserer Völker gehört. Seine Kennung ist uralt, und "
      u"niemand spricht gern darüber. Das Rätsel muss warten, denn ganz in der Nähe ist ein bewaffneter "
      u"Bergungstrupp der ARES gelandet. Vernichten Sie ihn, bevor er die Flugdaten in die Hände "
      u"bekommt.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. Die übrigen "
      u"Lager auf dem Eis sind mit uns befreundet. Verlieren wir alle Einheiten und Gebäude, ist die "
      u"Mission verloren.",
      u" Crash in the Pack Ice",
      u"Secure the crash site and destroy the recovery unit.",
      u"Crash in the Pack Ice\u8012Planet: Urdon\u8012Climate: ice desert\u8012People: Thoranians, "
      u"Devoken and Ilurians\u8012\u8012On Gotol ARES failed against the league of the three peoples. "
      u"It is now looking for raw materials where hardly anyone would expect them: on the ice planet "
      u"Urdon. Thoranians, Devoken and Ilurians have their camps here, and all three know by now what "
      u"an ARES landing means.\u8012\u8012An ARES spy plane has crashed over the pack ice. At the crash "
      u"site stands a radar that belongs to none of our peoples. Its identification is ancient, and "
      u"nobody likes to talk about it. The riddle must wait, for an armed ARES recovery unit has landed "
      u"close by. Destroy it before it gets its hands on the flight data.\u8012\u8012Orders: Destroy "
      u"all units and buildings of ARES. The other camps on the ice are friendly to us. If we lose all "
      u"units and buildings, the mission is lost.",
      0x3c,true},
    {53,
      u" Angriff auf die Xenitförderung",
      u"Zerschlagen Sie die Xenitförderung der ARES.",
      u"Angriff auf die Xenitförderung\u8012Planet: Urdon\u8012Klima: Eiswüste\u8012Volk: "
      u"Ilurer\u8012\u8012Der Bergungstrupp ist vernichtet, und die Flugdaten verraten, warum ARES "
      u"überhaupt auf Urdon ist: Sie fördert dort bereits Xenit, und zwar auf den Feldern der "
      u"Ilurer.\u8012\u8012Das ist unser Xenit, und niemand hat uns gefragt. Unsere Angriffswelle hat "
      u"die Förderanlage der ARES schwer getroffen, sie steht kurz vor dem Fall. Doch nun nähert sich "
      u"ein Entsatzverband, der uns eine Lektion erteilen soll. Vernichten Sie die Verstärkung, halten "
      u"Sie unsere Geschütztürme und sichern Sie die Xenitfelder für unser Volk.\u8012\u8012Auftrag: "
      u"Vernichten Sie alle Einheiten und Gebäude der ARES. Verlieren wir alle leichten Geschütztürme, "
      u"ist die Mission verloren.",
      u" Attack on the Xenite Mines",
      u"Smash the ARES xenite production.",
      u"Attack on the Xenite Mines\u8012Planet: Urdon\u8012Climate: ice desert\u8012People: "
      u"Ilurians\u8012\u8012The recovery unit is destroyed, and the flight data reveal why ARES is on "
      u"Urdon at all: it is already mining xenite there, on the fields of the Ilurians.\u8012\u8012This "
      u"is our xenite, and nobody has asked us. Our wave of attack has hit the ARES mining plant hard, "
      u"it is close to falling. But now a relief unit is approaching which is meant to teach us a "
      u"lesson. Destroy the reinforcements, hold our gun turrets and secure the xenite fields for our "
      u"people.\u8012\u8012Orders: Destroy all units and buildings of ARES. If we lose all light gun "
      u"turrets, the mission is lost.",
      0x04,true},
    {54,
      u" Das Erwachen im Eis",
      u"Eliminieren Sie die feindlichen Aufklärer im Sektor.",
      u"Das Erwachen im Eis\u8012Planet: Urdon\u8012Klima: Eiswüste\u8012Volk: "
      u"Golrathen\u8012\u8012ARES und die Ilurer haben sich um das Xenit von Urdon geschlagen. Nur "
      u"unser Radar an der Absturzstelle hat ihnen kurz zu denken gegeben. Wer es dort aufgestellt hat, "
      u"begreifen sie erst jetzt: wir, die Golrathen, der alte Feind der Allianz.\u8012\u8012Lange "
      u"haben wir unter dem Eis gewartet, während sich die Völker gegenseitig schwächten. Doch unsere "
      u"Sprengungen haben ganz Urdon erschüttert und uns verraten. ARES und die Ilurer haben sofort "
      u"einen Waffenstillstand geschlossen, und ein Aufklärungsverband rückt auf unsere Stellung vor. "
      u"Vernichten Sie die Späher, bevor sie die übrigen Völker warnen können.\u8012\u8012Auftrag: "
      u"Vernichten Sie alle Einheiten und Gebäude der ARES und ihrer Verbündeten. Verlieren wir alle "
      u"Einheiten und Gebäude, ist die Mission verloren.",
      u" Awakening in the Ice",
      u"Eliminate the enemy scouts in the sector.",
      u"Awakening in the Ice\u8012Planet: Urdon\u8012Climate: ice desert\u8012People: "
      u"Golrathians\u8012\u8012ARES and the Ilurians have fought over the xenite of Urdon. Only our "
      u"radar at the crash site made them stop and think for a moment. Only now do they understand who "
      u"put it there: we, the Golrathians, the old enemy of the Alliance.\u8012\u8012For a long time we "
      u"waited beneath the ice while the peoples weakened each other. But our blasting has shaken the "
      u"whole of Urdon and betrayed us. ARES and the Ilurians agreed a ceasefire at once, and a "
      u"reconnaissance unit is advancing on our position. Destroy the scouts before they can warn the "
      u"other peoples.\u8012\u8012Orders: Destroy all units and buildings of ARES and its allies. If we "
      u"lose all units and buildings, the mission is lost.",
      0x08,true},
    {55,
      u" Schlag ins Herz der Allianz",
      u"Zerschlagen Sie die Tritiumförderung auf Avares.",
      u"Schlag ins Herz der Allianz\u8012Planet: Avares\u8012Klima: gemäßigt\u8012Volk: "
      u"Golrathen\u8012\u8012Die Späher auf Urdon sind vernichtet. Ihr letzter Funkspruch kam noch "
      u"durch, doch er wird ARES nicht mehr helfen.\u8012\u8012Die Zeit der Rückkehr ist gekommen! Die "
      u"alte Allianz liegt in Trümmern, und die Völker zerfleischen sich gegenseitig - die perfekte "
      u"Gelegenheit, die Herrschaft über das gesamte System an uns zu reißen. Unsere "
      u"Invasionsstreitmacht ist bereits auf der feindlichen Heimatwelt Avares gelandet. Greifen Sie "
      u"die Lebensader von ARES an, vernichten Sie ihre Tritiumförderanlagen und stürzen Sie die "
      u"Verteidiger ins Chaos.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES "
      u"und der Ilurer. Erreicht ARES eine Tritiumförderung von 240 T/T oder verlieren wir alles, ist "
      u"die Mission verloren.",
      u" Blow to the Heart of the Alliance",
      u"Smash the tritium production on Avares.",
      u"Blow to the Heart of the Alliance\u8012Planet: Avares\u8012Climate: moderate\u8012People: "
      u"Golrathians\u8012\u8012The scouts on Urdon are destroyed. Their last radio message still got "
      u"through, but it will no longer help ARES.\u8012\u8012The time of return has come! The old "
      u"Alliance lies in ruins, and the peoples are tearing each other apart - the perfect opportunity "
      u"to seize control of the whole system. Our invasion force has already landed on the enemy home "
      u"world of Avares. Attack the lifeline of ARES, destroy their tritium plants and throw the "
      u"defenders into chaos.\u8012\u8012Orders: Destroy all units and buildings of ARES and the "
      u"Ilurians. If ARES reaches a tritium production of 240 T/T or we lose everything, the mission is "
      u"lost.",
      0x08,true},
    {56,
      u" Invasion auf Avares",
      u"Durchbrechen Sie die Verteidigung und vernichten Sie die Tritiumproduktion.",
      u"Invasion auf Avares\u8012Planet: Avares\u8012Klima: gemäßigt\u8012Volk: "
      u"Golrathen\u8012\u8012Die Späher der ARES sind vernichtet, doch die Ilurer konnten von Urdon "
      u"entkommen und die Allianz warnen.\u8012\u8012Die Ilurer haben sich aus Furcht vor unserer "
      u"Rückkehr wieder mit ARES verbündet, doch selbst vereint sind sie unserer militärischen "
      u"Übermacht nicht gewachsen. Unsere Landungstruppen stehen tief auf Avares. Zerschlagen Sie die "
      u"verbündeten Verteidigungslinien, unterbinden Sie die Tritiumförderung der Allianz vollständig "
      u"und brechen Sie den Widerstand auf ihrer Heimatwelt.\u8012\u8012Auftrag: Vernichten Sie alle "
      u"Einheiten und Gebäude der ARES. Erreicht ARES eine Tritiumförderung von 300 T/T oder verlieren "
      u"wir alles, ist die Mission verloren.",
      u" Invasion of Avares",
      u"Break through the defences and destroy the tritium production.",
      u"Invasion of Avares\u8012Planet: Avares\u8012Climate: moderate\u8012People: "
      u"Golrathians\u8012\u8012The ARES scouts are destroyed, but the Ilurians managed to escape from "
      u"Urdon and warn the Alliance.\u8012\u8012Out of fear of our return the Ilurians have allied "
      u"themselves with ARES again, but even united they are no match for our military superiority. Our "
      u"landing troops stand deep in Avares. Smash the allied lines of defence, put a complete stop to "
      u"the tritium production of the Alliance and break the resistance on their home "
      u"world.\u8012\u8012Orders: Destroy all units and buildings of ARES. If ARES reaches a tritium "
      u"production of 300 T/T or we lose everything, the mission is lost.",
      0x04,true},
    {57,
      u" Sicherung der Invasionsflotte",
      u"Halten Sie das Tritiumdepot mindestens 30 Minuten lang.",
      u"Sicherung der Invasionsflotte\u8012Planet: Avares\u8012Klima: gemäßigt\u8012Volk: "
      u"Golrathen\u8012\u8012Die Front auf Avares ist durchbrochen. Wer von der ARES übrig ist, kämpft "
      u"jetzt aus dem Verborgenen, während unsere Flotte für den nächsten Planeten betankt "
      u"wird.\u8012\u8012Verrat! Die Ilurer haben unseren geheimen Aufmarschplan für die Invasion von "
      u"Gotol an ARES weitergegeben. Ein kleines alliiertes Spezialkommando hat unsere Linien "
      u"infiltriert und versucht nun, unsere wichtigste Tritiumquelle auf Avares zu sprengen, um den "
      u"Start unserer Flotte zu sabotieren. Weisen Sie diese Saboteure in die Schranken und verteidigen "
      u"Sie die Förderanlagen 30 Minuten lang, bis die Invasionsflotte den Orbit verlassen "
      u"hat.\u8012\u8012Auftrag: Halten Sie 30 Minuten durch oder vernichten Sie das Spezialkommando. "
      u"Verlieren wir alle Tritiumpumpen, ist die Mission verloren.",
      u" Securing the Invasion Fleet",
      u"Hold the tritium depot for at least 30 minutes.",
      u"Securing the Invasion Fleet\u8012Planet: Avares\u8012Climate: moderate\u8012People: "
      u"Golrathians\u8012\u8012The front on Avares is broken. What is left of ARES now fights from "
      u"hiding, while our fleet is being fuelled for the next planet.\u8012\u8012Treason! The Ilurians "
      u"have passed on our secret plan for the invasion of Gotol to ARES. A small allied special unit "
      u"has infiltrated our lines and is now trying to blow up our most important tritium source on "
      u"Avares, to sabotage the launch of our fleet. Put these saboteurs in their place and defend the "
      u"plants for 30 minutes, until the invasion fleet has left orbit.\u8012\u8012Orders: Hold out for "
      u"30 minutes or destroy the special unit. If we lose all tritium pumps, the mission is lost.",
      0x04,true},
    {58,
      u" Landung auf Gotol",
      u"Etablieren Sie einen Brückenkopf auf Gotol.",
      u"Landung auf Gotol\u8012Planet: Gotol\u8012Klima: gemäßigt\u8012Volk: Golrathen\u8012\u8012Die "
      u"Flotte ist gestartet, aber durch den Verrat der Ilurer kennt ARES unser Ziel und hat seine "
      u"letzten Verbände vorausgeschickt.\u8012\u8012Trotz der schweren Sabotageakte gegen unsere "
      u"Treibstoffversorgung auf Avares hat unsere Invasionsflotte Gotol erreicht. Die Verteidiger sind "
      u"geschwächt, doch sie klammern sich verzweifelt an ihre letzten Sektoren und hoffen auf "
      u"Beistand: Thoraner, Devoken und Ilurer haben ihren Streit mit ARES vergessen, seit wir zurück "
      u"sind. Fressen Sie sich mit Ihren Landungstruppen tief in das Gebiet ein und zerschlagen Sie die "
      u"alliierte Gegenwehr, bevor sich eine geschlossene Front bilden kann.\u8012\u8012Auftrag: "
      u"Vernichten Sie alle Einheiten und Gebäude der ARES, der Thoraner, der Devoken und der Ilurer. "
      u"Verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Landing on Gotol",
      u"Establish a bridgehead on Gotol.",
      u"Landing on Gotol\u8012Planet: Gotol\u8012Climate: moderate\u8012People: "
      u"Golrathians\u8012\u8012The fleet has launched, but thanks to the treason of the Ilurians ARES "
      u"knows our destination and has sent its last units ahead.\u8012\u8012Despite the heavy sabotage "
      u"of our fuel supply on Avares our invasion fleet has reached Gotol. The defenders are weakened, "
      u"but they are clinging desperately to their last sectors and hoping for help: Thoranians, "
      u"Devoken and Ilurians have forgotten their quarrel with ARES since our return. Dig your landing "
      u"troops deep into the area and smash the allied resistance before a closed front can "
      u"form.\u8012\u8012Orders: Destroy all units and buildings of ARES, the Thoranians, the Devoken "
      u"and the Ilurians. If we lose all units and buildings, the mission is lost.",
      0x20,true},
    {59,
      u" Übermacht auf Gotol",
      u"Überrennen Sie den letzten Widerstandssektor auf Gotol.",
      u"Übermacht auf Gotol\u8012Planet: Gotol\u8012Klima: gemäßigt\u8012Volk: "
      u"Golrathen\u8012\u8012ARES hat Avares aufgegeben. Ihre letzten Truppen sind nach Gotol geflohen, "
      u"wo ausgerechnet ihre alten Gegner ihnen Schutz gewähren: Thoraner, Devoken und Ilurer fürchten "
      u"uns mehr als ARES.\u8012\u8012Da unsere Treibstoffversorgung auf Avares unbeschadet geblieben "
      u"ist, steht uns für die Invasion von Gotol unsere volle militärische Schlagkraft zur Verfügung. "
      u"Die Chancen der ARES, diesen Planeten zu halten, gehen gegen null. Entfesseln Sie ein "
      u"unerbittliches Trommelfeuer, überrennen Sie ihre Verteidigungsstellungen und treiben Sie die "
      u"Verteidiger vor sich her.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der "
      u"ARES, der Thoraner, der Devoken und der Ilurer. Verlieren wir alle Einheiten und Gebäude, ist "
      u"die Mission verloren.",
      u" Superior Force on Gotol",
      u"Overrun the last sector of resistance on Gotol.",
      u"Superior Force on Gotol\u8012Planet: Gotol\u8012Climate: moderate\u8012People: "
      u"Golrathians\u8012\u8012ARES has given up Avares. Its last troops have fled to Gotol, where of "
      u"all people their old enemies are giving them shelter: Thoranians, Devoken and Ilurians fear us "
      u"more than ARES.\u8012\u8012As our fuel supply on Avares has remained unharmed, our full "
      u"military power is at our disposal for the invasion of Gotol. The chances of ARES holding this "
      u"planet are close to zero. Unleash a merciless drumfire, overrun their defensive positions and "
      u"drive the defenders before you.\u8012\u8012Orders: Destroy all units and buildings of ARES, the "
      u"Thoranians, the Devoken and the Ilurians. If we lose all units and buildings, the mission is "
      u"lost.",
      0x20,true},
    {60,
      u" Vernichtung der Evakuierungsflotte",
      u"Zerstören Sie die letzte Radaranlage der Allianz innerhalb von 30 Minuten.",
      u"Vernichtung der Evakuierungsflotte\u8012Planet: Gotol\u8012Klima: gemäßigt\u8012Volk: "
      u"Golrathen\u8012\u8012Der Sektor ist gefallen, doch einem Teil der ARES ist im Trommelfeuer der "
      u"Ausbruch gelungen.\u8012\u8012Unser Vormarsch auf Gotol ist nicht mehr aufzuhalten. Die letzten "
      u"geschlagenen Verbände der ARES haben sich in einen einzigen Sektor zurückgezogen und versuchen, "
      u"ihre Truppen über Transportschiffe im Orbit zu evakuieren. Das gesamte Manöver hängt an einer "
      u"einzigen verbliebenen Radaranlage. Starten Sie einen Großangriff und vernichten Sie diese "
      u"Stellung innerhalb von 30 Minuten, um den feindlichen Truppen jeden Fluchtweg "
      u"abzuschneiden.\u8012\u8012Auftrag: Zerstören Sie die Radaranlage. Laufen die 30 Minuten ab oder "
      u"verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Destruction of the Evacuation Fleet",
      u"Destroy the last radar station of the Alliance within 30 minutes.",
      u"Destruction of the Evacuation Fleet\u8012Planet: Gotol\u8012Climate: moderate\u8012People: "
      u"Golrathians\u8012\u8012The sector has fallen, but part of ARES managed to break out during the "
      u"drumfire.\u8012\u8012Our advance on Gotol can no longer be stopped. The last beaten units of "
      u"ARES have withdrawn into a single sector and are trying to evacuate their troops by transport "
      u"ships in orbit. The whole manoeuvre depends on one single remaining radar station. Launch a "
      u"major attack and destroy this position within 30 minutes to cut off every escape "
      u"route.\u8012\u8012Orders: Destroy the radar station. If the 30 minutes run out or we lose all "
      u"units and buildings, the mission is lost.",
      0x04,true},
    {62,
      u" Verteidigung der Heimatwelt",
      u"Halten Sie den Außenposten auf Golkarath.",
      u"Verteidigung der Heimatwelt\u8012Planet: Golkarath\u8012Klima: vulkanisch\u8012Volk: "
      u"Golrathen\u8012\u8012Gotol gehört uns. Einige Transportschiffe der ARES waren jedoch schon im "
      u"Orbit, bevor ihr Radar fiel. Statt zu fliehen, haben sie Kurs auf unsere Heimat genommen, "
      u"während unsere Flotten weit entfernt kämpfen.\u8012\u8012Die Allianz wagt einen verzweifelten "
      u"Gegenangriff auf unsere Heimatwelt Golkarath! Ein erstes Landungskorps der ARES ist bereits "
      u"niedergegangen und rückt auf unseren vorgeschobenen Außenposten vor, um eine Schneise für ihre "
      u"Hauptstreitmacht zu schlagen. Unsere Scanner melden zudem schwere Meteoriteneinschläge im "
      u"Zielgebiet. Nutzen Sie die Befestigungen des Außenpostens und werfen Sie die Eindringlinge "
      u"zurück in die Lavafelder.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der "
      u"ARES. Verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Defence of the Home World",
      u"Hold the outpost on Golkarath.",
      u"Defence of the Home World\u8012Planet: Golkarath\u8012Climate: volcanic\u8012People: "
      u"Golrathians\u8012\u8012Gotol is ours. Some ARES transport ships, however, were already in orbit "
      u"before their radar fell. Instead of fleeing they have set course for our home, while our fleets "
      u"are fighting far away.\u8012\u8012The Alliance is risking a desperate counter-attack on our "
      u"home world of Golkarath! A first ARES landing corps has already come down and is advancing on "
      u"our forward outpost to clear a path for their main force. Our scanners also report heavy "
      u"meteorite impacts in the target area. Use the fortifications of the outpost and throw the "
      u"intruders back into the lava fields.\u8012\u8012Orders: Destroy all units and buildings of "
      u"ARES. If we lose all units and buildings, the mission is lost.",
      0x04,true},
    {63,
      u" Abwehrschlacht auf Golkarath",
      u"Stoppen Sie die alliierten Pioniere.",
      u"Abwehrschlacht auf Golkarath\u8012Planet: Golkarath\u8012Klima: vulkanisch\u8012Volk: "
      u"Golrathen\u8012\u8012Das erste Landungskorps ist am Außenposten zerbrochen. Es hat unsere "
      u"Garnisonen aber lange genug gebunden, um der Hauptstreitmacht an anderer Stelle die Landung zu "
      u"ermöglichen.\u8012\u8012Obwohl unsere Flotten im gesamten Sonnensystem Planet um Planet "
      u"erobern, ist es der ARES gelungen, auf Golkarath Fuß zu fassen. Ihre Pioniere und schweren "
      u"Verbände rücken nun auf unsere Hauptverteidigungslinie vor, um die Marschroute zu säubern. "
      u"Mobilisieren Sie Ihre Garnisonen und bereiten Sie den Angreifern einen verheerenden "
      u"Empfang.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. Verlieren wir "
      u"alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Defensive Battle on Golkarath",
      u"Stop the allied engineers.",
      u"Defensive Battle on Golkarath\u8012Planet: Golkarath\u8012Climate: volcanic\u8012People: "
      u"Golrathians\u8012\u8012The first landing corps broke at the outpost. But it tied down our "
      u"garrisons long enough for the main force to land elsewhere.\u8012\u8012Although our fleets are "
      u"conquering planet after planet throughout the solar system, ARES has managed to gain a foothold "
      u"on Golkarath. Their engineers and heavy units are now advancing on our main line of defence to "
      u"clear the route of march. Mobilise your garrisons and give the attackers a devastating "
      u"reception.\u8012\u8012Orders: Destroy all units and buildings of ARES. If we lose all units and "
      u"buildings, the mission is lost.",
      0x04,true},
    {64,
      u" Taktische Falle auf Golkarath",
      u"Locken Sie die Angreifer ins Kreuzfeuer.",
      u"Taktische Falle auf Golkarath\u8012Planet: Golkarath\u8012Klima: vulkanisch\u8012Volk: "
      u"Golrathen\u8012\u8012Sie haben ihre Pioniere aufgerieben, doch über den Landekopf der ARES "
      u"rollen ständig neue Truppen nach. Diesmal halten wir sie nicht auf, diesmal lassen wir sie "
      u"kommen.\u8012\u8012Die feindlichen Verbände dringen tiefer in unser Territorium vor, doch sie "
      u"bewegen sich auf unserem eigenen Boden. Unsere Kommandozentrale hat bereits mehrere "
      u"strategische Hubbrücken aktiviert, während der steigende Magmapegel die Bewegungsfreiheit der "
      u"Angreifer massiv einschränkt. Nutzen Sie das veränderte Terrain, manövrieren Sie die alliierten "
      u"Truppen in ein tödliches Kreuzfeuer und reiben Sie ihre Vorhut auf.\u8012\u8012Auftrag: "
      u"Vernichten Sie alle Einheiten und Gebäude der ARES. Verlieren wir alle Einheiten und Gebäude, "
      u"ist die Mission verloren.",
      u" Tactical Trap on Golkarath",
      u"Lure the attackers into the crossfire.",
      u"Tactical Trap on Golkarath\u8012Planet: Golkarath\u8012Climate: volcanic\u8012People: "
      u"Golrathians\u8012\u8012You wiped out their engineers, but new troops keep rolling in through "
      u"the ARES landing zone. This time we will not stop them, this time we let them "
      u"come.\u8012\u8012The enemy units are pushing deeper into our territory, but they are moving on "
      u"our own ground. Our command centre has already activated several strategic lift bridges, while "
      u"the rising magma level severely restricts the attackers' freedom of movement. Use the changed "
      u"terrain, manoeuvre the allied troops into a deadly crossfire and wipe out their "
      u"vanguard.\u8012\u8012Orders: Destroy all units and buildings of ARES. If we lose all units and "
      u"buildings, the mission is lost.",
      0x04,true},
    {76,
      u" Schutz des energetischen Herzens",
      u"Verteidigen Sie die Haupttritiumförderung auf Golkarath.",
      u"Schutz des energetischen Herzens\u8012Planet: Golkarath\u8012Klima: vulkanisch\u8012Volk: "
      u"Golrathen\u8012\u8012Die Vorhut ist im Kreuzfeuer vergangen. Ein zweiter Verband hat die Falle "
      u"jedoch umgangen und ist im Schatten der Schlacht weitermarschiert.\u8012\u8012Seit unsere "
      u"Flotten Thorgon verwüstet haben, kämpft ARES mit dem Mut der Verzweiflung. Es ist ihnen "
      u"gelungen, bis vor die Tore unserer Haupttritiumversorgung auf Golkarath vorzustoßen. Fällt "
      u"diese Anlage, kommt unsere gesamte Kriegsmaschinerie zum Erliegen. Riegeln Sie das energetische "
      u"Herz unseres Imperiums ab und vernichten Sie jeden Angreifer, der sich den Förderanlagen "
      u"nähert.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. Steht unsere "
      u"Tritiumförderung still, ist die Mission verloren.",
      u" Protecting the Energetic Heart",
      u"Defend the main tritium production on Golkarath.",
      u"Protecting the Energetic Heart\u8012Planet: Golkarath\u8012Climate: volcanic\u8012People: "
      u"Golrathians\u8012\u8012The vanguard perished in the crossfire. But a second unit avoided the "
      u"trap and marched on in the shadow of the battle.\u8012\u8012Since our fleets laid waste to "
      u"Thorgon, ARES has been fighting with the courage of despair. They have managed to push forward "
      u"to the gates of our main tritium supply on Golkarath. If this plant falls, our entire war "
      u"machine will grind to a halt. Seal off the energetic heart of our empire and destroy every "
      u"attacker who comes near the plants.\u8012\u8012Orders: Destroy all units and buildings of ARES. "
      u"If our tritium production comes to a stop, the mission is lost.",
      0x04,true},
    {77,
      u" Verteidigung der Schwerindustrie",
      u"Halten Sie den Hauptindustriekomplex gegen das Spezialkommando.",
      u"Verteidigung der Schwerindustrie\u8012Planet: Golkarath\u8012Klima: vulkanisch\u8012Volk: "
      u"Golrathen\u8012\u8012Sie haben den Angriff auf die Förderanlagen zurückgeschlagen, doch die "
      u"Schäden sind so schwer, dass die meisten Pumpen stillstehen.\u8012\u8012Der Ausfall unserer "
      u"Tritiumindustrie hat unseren Nachschub empfindlich getroffen, und nun hat der Feind auch noch "
      u"den Gebirgspass zu unserem Hauptindustriekomplex freigekämpft. Ein alliiertes Spezialkommando "
      u"rückt bereits vor, um unsere Waffenschmieden endgültig auszulöschen. Sammeln Sie alle "
      u"verfügbaren Einheiten um den Komplex und verhindern Sie die Zerstörung unserer "
      u"Industrieanlagen.\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. "
      u"Verlieren wir alle Gebäude, ist die Mission verloren.",
      u" Defence of the Heavy Industry",
      u"Hold the main industrial complex against the special unit.",
      u"Defence of the Heavy Industry\u8012Planet: Golkarath\u8012Climate: volcanic\u8012People: "
      u"Golrathians\u8012\u8012You beat back the attack on the plants, but the damage is so severe that "
      u"most of the pumps are standing still.\u8012\u8012The failure of our tritium industry has hit "
      u"our supplies hard, and now the enemy has also fought its way through the mountain pass to our "
      u"main industrial complex. An allied special unit is already advancing to wipe out our arms "
      u"factories for good. Gather all available units around the complex and prevent the destruction "
      u"of our industrial plants.\u8012\u8012Orders: Destroy all units and buildings of ARES. If we "
      u"lose all buildings, the mission is lost.",
      0x04,true},
    {65,
      u" Letztes Gefecht um das Hauptquartier",
      u"Verteidigen Sie das militärische Hauptquartier des Imperiums.",
      u"Letztes Gefecht um das Hauptquartier\u8012Planet: Golkarath\u8012Klima: vulkanisch\u8012Volk: "
      u"Golrathen\u8012\u8012Das Spezialkommando ist vernichtet, aber seine Sprengladungen waren schon "
      u"gelegt. Was in den Waffenschmieden noch stand, ist in der Nacht in die Luft "
      u"geflogen.\u8012\u8012Unsere Schwerindustrie liegt in Trümmern, und die Allianz steht direkt vor "
      u"den Toren unseres militärischen Hauptquartiers - der letzten und am stärksten befestigten "
      u"Bastion auf Golkarath. Dies ist die alles entscheidende Schlacht um die Zukunft unseres Volkes. "
      u"Entfesseln Sie die gesamte verbleibende Feuerkraft des Imperiums und zerschlagen Sie die finale "
      u"Offensive der ARES!\u8012\u8012Auftrag: Vernichten Sie alle Einheiten und Gebäude der ARES. "
      u"Verlieren wir alle Einheiten und Gebäude, ist die Mission verloren.",
      u" Last Stand at the Headquarters",
      u"Defend the military headquarters of the empire.",
      u"Last Stand at the Headquarters\u8012Planet: Golkarath\u8012Climate: volcanic\u8012People: "
      u"Golrathians\u8012\u8012The special unit is destroyed, but its explosive charges had already "
      u"been laid. Whatever still stood in the arms factories blew up during the night.\u8012\u8012Our "
      u"heavy industry lies in ruins, and the Alliance stands right at the gates of our military "
      u"headquarters - the last and most strongly fortified bastion on Golkarath. This is the decisive "
      u"battle for the future of our people. Unleash all the remaining firepower of the empire and "
      u"smash the final ARES offensive!\u8012\u8012Orders: Destroy all units and buildings of ARES. If "
      u"we lose all units and buildings, the mission is lost.",
      0x04,true}
};

std::u16string s_campaignNimm2German = u"Die Verteidigung von Kyrrdon";
std::u16string s_campaignNimm2English = u"The Defence of Kyrrdon";
std::u16string s_campaignInvasionGerman = u"Der Widerstand";
std::u16string s_campaignInvasionEnglish = u"The Resistance";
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
