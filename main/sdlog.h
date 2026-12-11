#pragma once
void sdlog_start(void);                    // as early as possible: catches every error from then on
void sdlog_card_ready(const char *dir);    // the card is mounted: write what waited, then append
void sdlog_card_gone(void);
