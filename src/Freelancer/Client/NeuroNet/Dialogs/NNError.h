// The modal error box ("Freelancer Encountered an Error", an explanation and an OK button).
//
// Raised by Open (non-blocking), RunModal (blocking on an ids string: the connect and login
// failures) and RunModalMessage (blocking on a narrow message: the fatal-error path of
// WinMain).
//
// Retail: freelancer.exe, class NN_Error.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>

class CNNTextControl;

class CNNError : public CWinControl, public CEventHandler
{
public:
    // No field of its own is written before Create.
    CNNError();
    ~CNNError() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    bool OnEvent(unsigned msgID) override;

    CNNTextControl* GetText() const { return m_Text; }
    CNNTextControl* GetTitle() const { return m_Title; }

    // Unless one is registered, build an NN_Error under parent, centre it, hide the title, set
    // the explanation to ids and capture the mouse. Returns at once.
    static void Open(unsigned ids, CWin3D* parent);
    // The registered NN_Error, or null.
    static CWin3D* Find();
    // Open's body, then pump frames (Sleep 10, PumpMessages, server step, Win3DUpdateAll, draw)
    // until the dialog is gone or the message queue sees WM_QUIT. updateServer picks
    // IServer::Update over the client/server run-permission handshake.
    static void RunModal(unsigned ids, bool updateServer, CWin3D* parent);
    // True at once when an NN_Error is already up; otherwise raise one with the title shown and
    // message (narrow, converted with mbstowcs) as the explanation, pump frames until it goes
    // away, and return g_NNErrorPending == 0.
    static bool RunModalMessage(char const* message);

private:
    // The software-cursor draw flag NNModalPauseGame returns.
    unsigned char m_CursorDrawFlag;
    CNNTextControl* m_Text;
    CWinControl* m_OkayButton;
    CWinControl* m_OkayText;
    CNNTextControl* m_Title;

private:
    // The dismiss sequence of every dismiss path: g_NNErrorPending = 0, the
    // parent's ProcessMessage with (WIN_MSG_CONFIRM_ANSWER, 0, 0),
    // NNModalResumeGame(m_CursorDrawFlag), ReleaseMouse, then the window tree deleted.
    void Dismiss();
};
