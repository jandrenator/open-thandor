/* Host test of the diplomacy arithmetic (include/thandor/gameplay/ai/diplomacy_core.h):
   g++ -std=c++17 -I include tools/test/diplomacy_test.cpp -o diplomacy_test && ./diplomacy_test */

#include <cstdio>

#include <thandor/gameplay/ai/diplomacy_core.h>

using namespace DiplomacyCore;

static int s_failed = 0;

static void Expect(const char *what,bool ok)
{
  std::printf("%s %s\n",ok ? "ok  " : "FAIL",what);
  if (!ok) s_failed++;
}

static Situation Equal()
{
  Situation situation;
  situation.ownStrength = 10000;
  situation.otherStrength = 10000;
  return situation;
}

int main()
{
  Situation situation = Equal();
  Expect("gleich stark, kein anderer Feind: abgelehnt, ohne Nutzen",
         Judge(situation).score < SCORE_PEACE && Judge(situation).refusal == Reason::NoUse);
  situation.commonEnemy = true;
  situation.otherEnemiesStrength = 10000;
  Expect("gleich stark mit gemeinsamem Feind: Frieden",Judge(situation).score >= SCORE_PEACE &&
                                                          Judge(situation).agreement == Reason::CommonEnemy);
  situation.attitude = -30;
  Expect("oft angegriffen: abgelehnt mit diesem Grund",Judge(situation).score < SCORE_PRICE &&
                                                          Judge(situation).refusal == Reason::Attacked);
  situation.attitude = -10;
  Expect("wenige Treffer: gegen Xenit",PeacePrice(Judge(situation).score) > 0);
  situation.attitude = 0;
  situation.otherStrength = 2000;
  Expect("viel schwaecherer Bittsteller: abgelehnt, KI ist staerker",Judge(situation).score < SCORE_PEACE &&
                                                                        Judge(situation).refusal == Reason::Stronger);
  situation.otherStrength = 40000;
  Expect("viel staerkerer Gegner: bietet selbst Frieden an, aus Furcht",
         Judge(situation).score >= SCORE_OFFER_PEACE && Judge(situation).agreement == Reason::Fear);
  Situation gifted = Equal();
  gifted.attitude = 60;
  Expect("viele Geschenke: Buendnis",Judge(gifted).score >= SCORE_ALLIANCE &&
                                        Judge(gifted).agreement == Reason::Helped);
  Situation hard = Equal();
  hard.level = 6;
  Expect("hoehere Stufe ist strenger",Judge(hard).score < Judge(Equal()).score);
  Expect("niemand hat Einheiten: keine Division durch 0",Judge(Situation{}).score < SCORE_PEACE);

  Expect("kein Preis bei Zustimmung oder klarer Ablehnung",PeacePrice(0) == 0 && PeacePrice(SCORE_PRICE - 1) == 0);
  Expect("Preis in Hunderterschritten, mindestens 200",PeacePrice(-1) == 200 && PeacePrice(-25) == 1000 &&
                                                          PeacePrice(-11) == 500);
  Expect("Treue ist nicht kaeuflich",BetrayalPrice(40,true) == 0);
  Expect("Buendnis kostet mehr als Frieden",BetrayalPrice(0,true) == 1000 && BetrayalPrice(0,false) == 700);
  Expect("wer sich aergert, ist billiger",BetrayalPrice(-15,true) < BetrayalPrice(0,true));

  Expect("Kapitulation nur schwach und zerstoert",Capitulates(100,10000,300,1000) && !Capitulates(100,10000,500,1000) &&
                                                     !Capitulates(5000,10000,300,1000));
  Expect("keine Kapitulation ohne eigene Truppen des Spielers oder ohne Gebaeude",
         !Capitulates(0,0,0,1000) && !Capitulates(0,1000,0,0));
  Expect("Zusammenschluss nur treu und schwach",WantsUnion(40,1000,4000) && !WantsUnion(39,1000,4000) &&
                                                  !WantsUnion(60,2000,4000));
  Expect("Haltung bleibt in den Grenzen",AddAttitude(55,20) == 60 && AddAttitude(-59,-5) == -60);
  Expect("500 Einheiten bringen 10 Punkte",GiftAttitude(500) == 10 && GiftAttitude(20) == 1 && GiftAttitude(0) == 0);
  std::printf(s_failed == 0 ? "alles in Ordnung\n" : "%d Fehler\n",s_failed);
  return s_failed != 0;
}
