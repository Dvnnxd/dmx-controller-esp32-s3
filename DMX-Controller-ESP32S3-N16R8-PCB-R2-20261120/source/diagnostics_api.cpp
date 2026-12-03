#include "web_controller.h"
#include "diagnostics_runtime.h"
#include <cstring>
bool WebController::diagnosticsGet() {
  bool report=!strcmp(request_.path,"/api/diagnostics/report");
  if(!report && strcmp(request_.path,"/api/diagnostics"))return false;
  // Histories are small and serialized only on demand. The existing HTTP
  // writer sends the fixed snapshot in bounded chunks between controller loops.
  if(addressing_.busy()) {message(503,"Diagnostics snapshot deferred during address write");return true;}
  size_t n=diagnostics.serialize(diagnosticsResponse_,sizeof(diagnosticsResponse_),true);
  if(!n) {message(503,"Diagnostics report exceeds bounded buffer");return true;}
  if(report)strcpy(responseCookie_,"Content-Disposition: attachment; filename=burnin_report.json\r\n");
  respond(200,"application/json; charset=utf-8",diagnosticsResponse_,n);return true;
}
bool WebController::diagnosticsDispatch(const WebForm& form) {
  if(strncmp(request_.path,"/api/diagnostics/",17))return false;
  if(addressing_.busy()||rebootPending_) {message(409,"Wait for address write / restart before diagnostics controls");return true;}
  bool okay=false;
  if(!strcmp(request_.path,"/api/diagnostics/start")) {
    uint32_t hours;
    if(form.count()!=1||!WebForm::number(form.get("hours"),1,168,hours)) {message(400,"Duration must be 1-168 hours");return true;}
    okay=diagnostics.startSession(millis(),hours);
  } else if(!strcmp(request_.path,"/api/diagnostics/stop")&&!form.count())okay=diagnostics.stopSession(millis());
  else if(!strcmp(request_.path,"/api/diagnostics/reset")&&!form.count())okay=diagnostics.clearCounters(millis());
  else if(!strcmp(request_.path,"/api/diagnostics/rules")) {
    DiagnosticRules r=diagnostics.rules;uint32_t warning,critical,block,drop,dmx,scene,network,sd,sample;
    if(diagnostics.session.running) {message(409,"Stop burn-in before changing thresholds");return true;}
    if(form.count()!=9 || !WebForm::number(form.get("heapWarning"),10240,500000,warning) ||
       !WebForm::number(form.get("heapCritical"),1024,499999,critical) || critical>=warning ||
       !WebForm::number(form.get("largestBlockWarning"),1024,500000,block) ||
       !WebForm::number(form.get("memoryDropPercent"),5,90,drop) ||
       !WebForm::number(form.get("dmxTimeoutMs"),500,60000,dmx) ||
       !WebForm::number(form.get("sceneTimeoutMs"),500,60000,scene) ||
       !WebForm::number(form.get("networkTimeoutMs"),5000,600000,network) ||
       !WebForm::number(form.get("sdErrorThreshold"),1,100,sd) ||
       !WebForm::number(form.get("sampleIntervalMs"),10000,3600000,sample)) {message(400,"Invalid diagnostic thresholds");return true;}
    r.heapWarning=warning;r.heapCritical=critical;r.largestBlockWarning=block;r.memoryDropPercent=drop;
    r.dmxTimeoutMs=dmx;r.sceneTimeoutMs=scene;r.networkTimeoutMs=network;r.sdErrorThreshold=sd;r.sampleIntervalMs=sample;
    diagnostics.rules=r;diagnostics.event(millis(),DiagnosticLevel::INFO,"SYSTEM","Diagnostic thresholds updated (RAM only)");okay=true;
  } else {message(400,"Invalid diagnostics action");return true;}
  if(okay)rotateToken();
  message(okay?200:409,okay?"Diagnostics updated; controller output unchanged":"Action rejected / persistence failed. Refresh diagnostics; stop active session before reset.");return true;
}
