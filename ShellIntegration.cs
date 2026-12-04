using System;
using System.Threading;
using System.Runtime.InteropServices;
using System.Windows.Threading;
public static partial class Program {
 [DllImport("shell32.dll",CharSet=CharSet.Unicode)]static extern int SetCurrentProcessExplicitAppUserModelID(string id);
 const string ActivationEvent="Local\\KapoySticky.Activate.V1";
 static EventWaitHandle? activationEvent;
 static RegisteredWaitHandle? activationWait;
 static void SignalExistingInstance(){try{using var e=EventWaitHandle.OpenExisting(ActivationEvent);e.Set();}catch(WaitHandleCannotBeOpenedException){}}
 static void StartInstanceListener(){
  activationEvent=new EventWaitHandle(false,EventResetMode.AutoReset,ActivationEvent);
  activationWait=ThreadPool.RegisterWaitForSingleObject(activationEvent,(_,_)=>{if(!app.Dispatcher.HasShutdownStarted)app.Dispatcher.BeginInvoke(DispatcherPriority.Normal,new Action(()=>{if(!exiting)Dashboard();}));},null,Timeout.Infinite,false);
 }
 static void StopInstanceListener(){activationWait?.Unregister(null);activationWait=null;activationEvent?.Dispose();activationEvent=null;}
}
