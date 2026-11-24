/*
Atanua Real-Time Logic Simulator
Copyright (c) 2008-2014 Jari Komppa

This software is provided 'as-is', without any express or implied
warranty. In no event will the authors be held liable for any damages
arising from the use of this software.
Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
claim that you wrote the original software. If you use this software
in a product, an acknowledgment in the product documentation would be
appreciated but is not required.

2. Altered source versions must be plainly marked as such, and must not be
misrepresented as being the original software.

3. This notice may not be removed or altered from any source
distribution.
*/
#include "atanua.h"
#include "atanua_internal.h" // for TITLE

extern int gCliMode;                    // main.cpp: set for command line modes
static int okcancel_ui(const char *prompt);

char * gFilename = NULL;
char * gAltFilename = NULL;


FILE * openfileinsamedir(const char * aFname)
{
	char temp[1024];
	temp[0] = 0;
	if (gFilename)
	{
		strcat(temp,gFilename);
		int i = strlen(temp);
		while (i > 0 && temp[i] != '\\' && temp[i] != '/') i--;
		temp[i+1] = 0;
	}
	else
	if (gAltFilename)
	{
		strcat(temp, gAltFilename);
		int i = strlen(temp);
		while (i > 0 && temp[i] != '\\' && temp[i] != '/') i--;
		temp[i+1] = 0;
	}
	strcat(temp,aFname);
	
	return fopen(temp, "rb");
}

static void settitle(const char *aTitle)
{
#ifdef WINDOWS_VERSION
    // file names come from the ANSI file dialogs; SDL wants UTF-8
    wchar_t wide[1024];
    char utf8[2048];
    if (MultiByteToWideChar(CP_ACP, 0, aTitle, -1, wide, 1024) > 0 &&
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, 2048, NULL, NULL) > 0)
    {
        SDL_SetWindowTitle(gWindow, utf8);
        return;
    }
#endif
    SDL_SetWindowTitle(gWindow, aTitle);
}

void resetfilename()
{
	delete[] gFilename;
	gFilename = NULL;
    char temp[256];
    sprintf(temp, "%s - %s", TITLE, gConfig.mUserInfo);
    settitle(temp);  
}

void storefilename(const char *fn)
{	
	if (!fn)
	{
		resetfilename();
		return;
	}

    if (gFilename)
    {
        delete[] gFilename;
    }    

	if (gAltFilename)
    {
        delete[] gAltFilename;
    }    
    
    gFilename = mystrdup(fn);
    gAltFilename = mystrdup(fn);

	const char * pt = strrchr(fn,'\\');
    
    if (pt == NULL) 
        pt = strrchr(fn,'/');

    if (pt == NULL) 
    {
        pt = fn; 
    }
    else
	{
		pt++;
	}

    char temp[1024];
    sprintf(temp, "%s - " TITLE " - %s", pt, gConfig.mUserInfo);
    settitle(temp);  
	
}

#ifdef WINDOWS_VERSION

#include <windows.h> // dialogs
#include <direct.h> // directory handling
#include "SDL_syswm.h" // to get current window handle

static HWND getnativewindow()
{
    SDL_SysWMinfo wmInfo;
    SDL_VERSION(&wmInfo.version);
    if (gWindow && SDL_GetWindowWMInfo(gWindow, &wmInfo))
        return wmInfo.info.win.window;
    return NULL;
}

FILE * openfiledialog(const char *title)
{
    // save app dir
    int curdrive = _getdrive();
    char path[1024];
    _getdcwd(curdrive, path, 1024);

    HWND hWnd = getnativewindow();
    OPENFILENAMEA ofn;
    char szFileName[1024] = "";

    ZeroMemory(&ofn, sizeof(ofn));

    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hWnd;
    if (title == NULL)
        ofn.lpstrFilter = "Atanua Design Files (*.atanua)\0*.atanua\0All Files (*.*)\0*.*\0\0";
    else
        ofn.lpstrFilter = "All Files (*.*)\0*.*\0\0";
    ofn.nMaxFile = 1024;

    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrFile = szFileName;

    if (title == NULL)
    {
        ofn.lpstrDefExt = "atanua";

        if (gFilename)
		{
            strcpy(szFileName, gFilename);
			int i = 0;
			while (szFileName[i])
			{
				if (szFileName[i] == '/')
					szFileName[i] = '\\';
				i++;
			}
		}
        
        ofn.lpstrTitle = "Open Atanua design file";
    }
    else
        ofn.lpstrTitle = title;


    FILE * f = NULL;

    if(GetOpenFileNameA(&ofn))
    {
        f = fopen(szFileName, "rb");
        if (title == NULL)
            storefilename(szFileName);
    }

    // return to app dir
    _chdir(path);
    return f;
}

FILE * savefiledialog(const char *title)
{
    // save app dir
    int curdrive = _getdrive();
    char path[1024];
    _getdcwd(curdrive, path, 1024);

    HWND hWnd = getnativewindow();

    OPENFILENAMEA ofn;
    char szFileName[1024] = "";

    ZeroMemory(&ofn, sizeof(ofn));

    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hWnd;
    ofn.lpstrFile = szFileName;

    if (title == NULL)
    {
        ofn.lpstrFilter = "Atanua Design Files (*.atanua)\0*.atanua\0All Files (*.*)\0*.*\0\0";
        ofn.lpstrDefExt = "atanua";
        ofn.lpstrTitle = "Save Atanua design file";
    }
    else
    {
        ofn.lpstrFilter = "All Files (*.*)\0*.*\0\0";
        ofn.lpstrTitle = title;
    }
    ofn.nMaxFile = 1024;
    ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT;

    if (gFilename)
	{
        strcpy(szFileName, gFilename);
		int i = 0;
		while (szFileName[i])
		{
			if (szFileName[i] == '/')
				szFileName[i] = '\\';
			i++;
		}
	}

    FILE * f = NULL;

    if(GetSaveFileNameA(&ofn))
    {
        f = fopen(szFileName, "wb");
        storefilename(szFileName);
    }

    // return to app dir
    _chdir(path);

    return f;
}

int okcancel(const char *prompt)
{
    if (gCliMode) { fprintf(stderr, "atanua: %s (continuing)\n", prompt); return 1; }
    return okcancel_ui(prompt);
}
static int okcancel_ui(const char *prompt)
{
    HWND hWnd = getnativewindow();
    if (MessageBoxA(hWnd,prompt,TITLE,MB_OKCANCEL | MB_ICONWARNING) == IDOK)
        return 1;
    return 0;
}

void gotoappdirectory(int parc, char ** pars)
{
    char buf[1024];
    GetModuleFileNameA(GetModuleHandle(0), &buf[0], 1024);
    char *rch = strrchr(buf, '\\');
    if (rch == NULL) return;
    *rch = 0;
    _chdir(buf);
}

void *opendll(const char *dllfilename)
{
    HMODULE dllh = LoadLibraryA(dllfilename);
    return (void*)dllh;
}

void *getdllproc(void *dllhandle, const char *procname)
{
    HMODULE dllh = (HMODULE)dllhandle;
    return (void*)GetProcAddress(dllh, procname);
}

#endif

/////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////

#ifdef OSX_VERSION

#include <dlfcn.h> // dll functions

#define OSX_COCOA // comment out for carbon

#ifdef OSX_COCOA

// from cocoadialogs.m
extern "C" int doOpenDialog(char *buf, const char *title);
extern "C" int doSaveDialog(char *buf, const char *title);
extern "C" int showWarning(const char *str);

FILE * openfiledialog(const char *title)
{
  char temp[1024];

  if (doOpenDialog(temp, (title == NULL)?"Open Atanua Design File":title))
  {
      if (title==NULL)
        storefilename(temp);
    return fopen(temp, "rb");
  }
  return NULL;
}

FILE * savefiledialog(const char *title)
{
  char temp[1024];

  if (doSaveDialog(temp, (title == NULL)?"Save Atanua Design File":title))
  {
    if (title == NULL)
      storefilename(temp);
    return fopen(temp, "wb");
  }
  return NULL;
}

int okcancel(const char *prompt)
{
    if (gCliMode) { fprintf(stderr, "atanua: %s (continuing)\n", prompt); return 1; }
    return okcancel_ui(prompt);
}
static int okcancel_ui(const char *prompt)
{
  return showWarning(prompt);
}

#else // carbon

#include <SDL_syswm.h>
#include <Carbon/Carbon.h>

static void 
FSMakeFSRef(
  FSVolumeRefNum volRefNum,
  SInt32 dirID,
  ConstStr255Param name,
  FSRef *ref)
{
  FSRefParam  pb;
  
  pb.ioVRefNum = volRefNum;
  pb.ioDirID = dirID;
  pb.ioNamePtr = (const StringPtr)name;
  pb.newRef = ref;
  PBMakeFSRefSync(&pb);
}

static void
FSMakePath(
  SInt16 volRefNum,
  SInt32 dirID,
  ConstStr255Param name,
  UInt8 *path,
  UInt32 maxPathSize)
{
  FSRef    ref;
    
  /* convert the inputs to an FSRef */
  FSMakeFSRef(volRefNum, dirID, name, &ref);
  
  /* and then convert the FSRef to a path */
  FSRefMakePath(&ref, path, maxPathSize);
}

FILE * openfiledialog(const char *title)
{
    NavDialogRef fod;
    NavDialogCreationOptions opts;
    NavReplyRecord reply;
    AEKeyword keyword;
    FSSpec filespec;
    DescType actualtype;
    Size actualsize;
    
    NavGetDefaultDialogCreationOptions(&opts);
    
    NavCreateGetFileDialog (
     &opts, //const NavDialogCreationOptions *inOptions,
     NULL, //NavTypeListHandle inTypeList,
     NULL, //NavEventUPP inEventProc,
     NULL, //NavPreviewUPP inPreviewProc,
     NULL, //NavObjectFilterUPP inFilterProc,
     NULL, //void *inClientData,
     &fod //NavDialogRef *outDialog
    );
    
    FILE * f = NULL;
    
    NavDialogRun(fod);
    NavDialogGetReply(fod, &reply);
    // check
    if (reply.validRecord)
    {
        AEGetNthPtr(&(reply.selection), 1,
                                   typeFSS, &keyword,
                                   &actualtype, &filespec,
                                   sizeof(FSSpec),
                                   &actualsize);  
        char temp[256];
        FSMakePath(filespec.vRefNum, filespec.parID, filespec.name, (UInt8*)temp, 256);
        f = fopen(temp, "rb");
        if (title == NULL)
            storefilename(temp);        
    }
    NavDisposeReply(&reply);  
    NavDialogDispose(fod);  
    return f;
}

FILE * savefiledialog(const char* title)
{
    NavDialogRef fod;
    NavDialogCreationOptions opts;
    NavReplyRecord reply;
    AEKeyword keyword;
    FSSpec filespec;
    DescType actualtype;
    Size actualsize;
    
    NavGetDefaultDialogCreationOptions(&opts);
    
    NavCreatePutFileDialog (
    &opts, //const NavDialogCreationOptions *inOptions,
    'Atea', //OSType inFileType,
    kNavGenericSignature, //OSType inFileCreator,
    NULL, //NavEventUPP inEventProc,
    NULL, //void *inClientData,
    &fod //NavDialogRef *outDialog
    );
    
    
    FILE * f = NULL;
    
    NavDialogRun(fod);
    NavDialogGetReply(fod, &reply);
    
    // check
    if (reply.validRecord)
    {
        AEGetNthPtr(&(reply.selection), 1,
                                   typeFSS, &keyword,
                                   &actualtype, &filespec,
                                   sizeof(FSSpec),
                                   &actualsize);  
        char temp[256];
        char fn[256];
        FSMakePath(filespec.vRefNum, filespec.parID, filespec.name, (UInt8*)temp, 256);
        CFStringGetCString(reply.saveFileName,fn,256,kCFStringEncodingNonLossyASCII);
        strcat(temp, "/");
        strcat(temp, fn);
        if (strstr(temp, ".atanua") == NULL)
            strcat(temp,".atanua");
        f = fopen(temp, "wb");
        if (title == NULL)
            storefilename(temp);
    }
    NavDisposeReply(&reply);  
    NavDialogDispose(fod);  
    return f;
}

int okcancel(const char *prompt)
{
    if (gCliMode) { fprintf(stderr, "atanua: %s (continuing)\n", prompt); return 1; }
    return okcancel_ui(prompt);
}
static int okcancel_ui(const char *prompt)
{
  unsigned char temp[257];
  temp[0] = 0;
  while (prompt[temp[0]])
  {
    temp[temp[0]+1] = (unsigned char)prompt[temp[0]];
    temp[0]++;
    if (temp[0] == 0xff) break;
  } 
  
  // By default, the StandardAlert only shows the 'OK' button. In order to get the
  // 'Cancel' to show as well, we need to fill out this structure. Fun.
  SInt16 result;
  AlertStdAlertParamRec alertparams;
  alertparams.movable = true;
  alertparams.helpButton = false;
  alertparams.filterProc = NULL;
  alertparams.defaultText = (const unsigned char*)-1;
  alertparams.cancelText = (const unsigned char*)-1;
  alertparams.otherText = NULL;
  alertparams.defaultButton = kAlertStdAlertCancelButton;
  alertparams.cancelButton = kAlertStdAlertOKButton;
  alertparams.position = kWindowDefaultPosition;
  
  StandardAlert (
     kAlertCautionAlert, //AlertType inAlertType,
     (ConstStr255Param)temp, //ConstStr255Param inError,
     NULL, //ConstStr255Param inExplanation,
     &alertparams, //const AlertStdAlertParamRec *inAlertParam,
     &result//SInt16 *outItemHit
  );  
  if (result == kAlertStdAlertOKButton)
    return 1;
  return 0;
}

#endif

void gotoappdirectory(int parc, char ** pars)
{
  // Handled in sdl's objective-c "main" source
}

void *opendll(const char *dllfilename)
{
    void* library = dlopen(dllfilename, RTLD_LAZY);
    return library;
}

void *getdllproc(void *dllhandle, const char *procname)
{
    void *library = dllhandle;
    return dlsym(library,procname);
}
#endif

/////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////

#ifdef LINUX_VERSION

// Linux: no GTK dependency. File dialogs go through zenity or kdialog (whichever is
// installed, so the desktop's own dialog is used), message boxes through SDL. This
// keeps the binary self-contained enough to ship as an AppImage.

#include <dlfcn.h> // dll functions
#include <unistd.h>
#include <limits.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <string>

static char gConfigPath[PATH_MAX] = "atanua.xml";

const char *configfilename()
{
    return gConfigPath;
}

static bool havecommand(const char *aName)
{
    const char *path = getenv("PATH");
    if (!path)
        path = "/usr/local/bin:/usr/bin:/bin";
    std::string p(path);
    size_t start = 0;
    while (start <= p.size())
    {
        size_t end = p.find(':', start);
        if (end == std::string::npos)
            end = p.size();
        std::string dir = p.substr(start, end - start);
        if (dir.empty())
            dir = ".";
        std::string full = dir + "/" + aName;
        if (access(full.c_str(), X_OK) == 0)
            return true;
        start = end + 1;
    }
    return false;
}

// Single-quote a string for /bin/sh.
static std::string shellquote(const char *aStr)
{
    std::string r = "'";
    for (const char *c = aStr; *c; c++)
    {
        if (*c == '\'')
            r += "'\\''";
        else
            r += *c;
    }
    r += "'";
    return r;
}

// Runs a dialog command and returns the first line it prints (the chosen path).
static bool rundialog(const std::string &aCmd, char *aOut, int aOutSize)
{
    std::string cmd = aCmd + " 2>/dev/null";
    FILE *p = popen(cmd.c_str(), "r");
    if (!p)
        return false;
    aOut[0] = 0;
    if (!fgets(aOut, aOutSize, p))
        aOut[0] = 0;
    int status = pclose(p);
    int len = strlen(aOut);
    while (len > 0 && (aOut[len - 1] == '\n' || aOut[len - 1] == '\r'))
        aOut[--len] = 0;
    return status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 0 && len > 0;
}

static void showerror(const char *aMsg)
{
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Atanua", aMsg, gWindow);
}

// Directory the dialog should start in: the current design's folder, else $HOME.
static std::string startdir()
{
    if (gFilename && gFilename[0] == '/')
    {
        std::string d(gFilename);
        size_t slash = d.rfind('/');
        return d.substr(0, slash + 1);
    }
    const char *home = getenv("HOME");
    std::string d = home ? home : "/";
    if (d.empty() || d[d.size() - 1] != '/')
        d += "/";
    return d;
}

// aSave: 0 = open, 1 = save. aDesign: filter for .atanua files.
static bool select_file(char *aBuf, int aBufSize, int aSave, const char *aTitle, bool aDesign)
{
    std::string start = startdir();
    if (aSave && gFilename)
    {
        const char *base = strrchr(gFilename, '/');
        start += base ? base + 1 : gFilename;
    }

    std::string cmd;
    if (havecommand("zenity"))
    {
        cmd = "zenity --file-selection --title=" + shellquote(aTitle) +
              " --filename=" + shellquote(start.c_str());
        if (aSave)
            cmd += " --save";
        if (aDesign)
            cmd += " --file-filter='Atanua designs | *.atanua' --file-filter='All files | *'";
    }
    else if (havecommand("kdialog"))
    {
        cmd = std::string("kdialog --title ") + shellquote(aTitle) +
              (aSave ? " --getsavefilename " : " --getopenfilename ") +
              shellquote(start.c_str());
        if (aDesign)
            cmd += " 'Atanua designs (*.atanua)'";
    }
    else
    {
        showerror("No file dialog helper found.\n\n"
                  "Install zenity (GNOME and most desktops) or kdialog (KDE)\n"
                  "to open and save files.");
        return false;
    }

    if (!rundialog(cmd, aBuf, aBufSize))
        return false;

    struct stat st;
    if (stat(aBuf, &st) == 0 && S_ISDIR(st.st_mode))
        return false;
    return true;
}

FILE * openfiledialog(const char *title)
{
    char temp[PATH_MAX];
    if (!select_file(temp, sizeof(temp) - 8, 0,
                     (title == NULL) ? "Open Atanua design file" : title, title == NULL))
        return NULL;

    FILE *f = fopen(temp, "rb");
    if (f && title == NULL)
        storefilename(temp);
    return f;
}

FILE * savefiledialog(const char *title)
{
    char temp[PATH_MAX];
    if (!select_file(temp, sizeof(temp) - 8, 1,
                     (title == NULL) ? "Save Atanua design file" : title, title == NULL))
        return NULL;

    if (strstr(temp, ".atanua") == NULL)
        strcat(temp, ".atanua");
    FILE *f = fopen(temp, "wb");
    if (!f)
    {
        char msg[PATH_MAX + 64];
        snprintf(msg, sizeof(msg), "Unable to write\n%s\n\n%s", temp, strerror(errno));
        showerror(msg);
        return NULL;
    }
    if (title == NULL)
        storefilename(temp);
    return f;
}

int okcancel(const char *prompt)
{
    if (gCliMode) { fprintf(stderr, "atanua: %s (continuing)\n", prompt); return 1; }
    return okcancel_ui(prompt);
}
static int okcancel_ui(const char *prompt)
{
    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel" },
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "OK" },
    };
    SDL_MessageBoxData data;
    memset(&data, 0, sizeof(data));
    data.flags = SDL_MESSAGEBOX_WARNING;
    data.window = gWindow;
    data.title = "Atanua";
    data.message = prompt;
    data.numbuttons = 2;
    data.buttons = buttons;
    int hit = 0;
    if (SDL_ShowMessageBox(&data, &hit) < 0)
    {
        fprintf(stderr, "%s\n(no message box available, assuming OK)\n", prompt);
        return 1;
    }
    return hit == 1;
}

static bool hasdata(const std::string &aDir)
{
    return access((aDir + "/data/fonts/Inter-Medium.ttf").c_str(), R_OK) == 0;
}

static void mkdirs(const std::string &aPath)
{
    for (size_t i = 1; i <= aPath.size(); i++)
    {
        if (i == aPath.size() || aPath[i] == '/')
            mkdir(aPath.substr(0, i).c_str(), 0755);
    }
}

void gotoappdirectory(int parc, char ** pars)
{
    // A design given on the command line is relative to the caller's directory;
    // make it absolute before we change directory.
    if (parc > 1 && pars[1] && pars[1][0] != '/')
    {
        char *abs = realpath(pars[1], NULL);
        if (abs)
            pars[1] = abs;
    }

    // Find the directory with the assets: next to the real executable (portable
    // layout, works through symlinks and $PATH), or ../share/atanua-next for an
    // installed / AppImage layout.
    char exe[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n > 0)
        exe[n] = 0;
    else
    {
        strncpy(exe, pars[0], sizeof(exe) - 1);
        exe[sizeof(exe) - 1] = 0;
    }
    std::string bindir(exe);
    size_t slash = bindir.rfind('/');
    bindir = (slash == std::string::npos) ? std::string(".") : bindir.substr(0, slash);

    const char *candidates[] = { "", "/../share/atanua-next" };
    for (unsigned i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++)
    {
        std::string dir = bindir + candidates[i];
        if (hasdata(dir))
        {
            if (chdir(dir.c_str()) != 0)
                perror("chdir");
            break;
        }
    }

    // Config: keep using atanua.xml in the app directory when it is writable
    // (portable / source-tree use, same as before). Otherwise (system install,
    // read-only AppImage mount) use $XDG_CONFIG_HOME/atanua-next/atanua.xml.
    bool local = (access("atanua.xml", F_OK) == 0) ? (access("atanua.xml", W_OK) == 0)
                                                    : (access(".", W_OK) == 0);
    if (!local)
    {
        std::string dir;
        const char *xdg = getenv("XDG_CONFIG_HOME");
        if (xdg && xdg[0] == '/')
            dir = xdg;
        else
        {
            const char *home = getenv("HOME");
            dir = std::string(home ? home : "/tmp") + "/.config";
        }
        dir += "/atanua-next";
        mkdirs(dir);
        snprintf(gConfigPath, sizeof(gConfigPath), "%s/atanua.xml", dir.c_str());
    }
}

void* opendll(const char *dllfilename)
{
    void* library = dlopen(dllfilename, RTLD_LAZY);
    return library;
}

void *getdllproc(void* dllhandle, const char *procname)
{
    void* library = dllhandle;
    return dlsym(library,procname);
}
#else

const char *configfilename()
{
    return "atanua.xml";
}

#endif
