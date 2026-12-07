#include "confirm.h"
#include "nextion_main.h"
#include "ui.h"

// askT and askD hold 40 characters, and a text may carry escapes.
const size_t CONFIRM_TEXT_SIZE = 81;

bool confirmOpen = false;
char confirmTitle[CONFIRM_TEXT_SIZE] = "";
char confirmDetail[CONFIRM_TEXT_SIZE] = "";
ConfirmAction confirmYes = nullptr;
ConfirmAction confirmCancel = nullptr;
uint8_t confirmReturnPage = MAIN_PAGE;

void askConfirm(const char *title, const char *detail, ConfirmAction onYes,
                ConfirmAction onCancel, uint8_t returnPage) {
  strlcpy(confirmTitle, title, sizeof(confirmTitle));
  strlcpy(confirmDetail, detail, sizeof(confirmDetail));
  confirmYes = onYes;
  confirmCancel = onCancel;
  confirmReturnPage = returnPage;
  confirmOpen = true;
  showPage(CONFIRM_PAGE);
}

void closeConfirm() { confirmOpen = false; }

// The texts are the callers': names in them are escaped already.
void showConfirmPage() {
  if (!confirmOpen) {
    return;
  }
  NEXTION_PRINT("askT.txt=\"%s\"", confirmTitle);
  NEXTION_PRINT("askD.txt=\"%s\"", confirmDetail);
  // Only Cancel: Yes stops reacting, and its place is painted over in the
  // dialog's colour.
  if (!confirmYes) {
    NEXTION_PRINT("vis askB1,0");
    NEXTION_PRINT("fill 332,190,112,41,12645");
  } else {
    NEXTION_PRINT("vis askB1,1");
  }
}

void onConfirmTouch(uint8_t id, bool pressed) {
  if (pressed || !confirmOpen) {
    return;
  }
  ConfirmAction action;
  switch (id) {
  case CONFIRM_ASK_B0:
    action = confirmCancel;
    break;
  case CONFIRM_ASK_B1:
    if (!confirmYes) {
      return;
    }
    action = confirmYes;
    break;
  default:
    return;
  }
  confirmOpen = false;
  if (action) {
    action();
  }
  // The action may have asked the next question, or shown a page itself.
  if (!confirmOpen && nextionPage == CONFIRM_PAGE) {
    showPage(confirmReturnPage);
  }
}
