# SPDX-License-Identifier: GPL-3.0-only
# Public synthetic UI fixture; never connects to a controller.
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from pathlib import Path
import json,time,os
root=Path(__file__).resolve().parents[2]
state={'account':False,'login_at':0,'login_fail':False,'step':0,'pair':False,'event':0,'posts':[]}
keypads=[{'id':'C0:00:00:00:00:01','address':'C0:00:00:00:00:01','name':'Outside','model':'Keypad Touch','generation':1,'connected':False,'battery':78,'battery_age_ms':1200},{'id':'C0:00:00:00:00:02','address':'C0:00:00:00:00:02','name':'Inside','model':'Keypad Touch','generation':1,'connected':False,'battery':-1,'battery_age_ms':None}]
access={'schema':8,'profiles':[{'slot':1,'name':'Open','schedule':0,'actions':[1],'conditions':['ok']},{'slot':2,'name':'Notify','schedule':0,'actions':[2],'conditions':['ok']}],'board':{'schema':4,'target':'esp32c3','name':'Public board A','gpio':[3,4,10],'reserved_gpio':[],'led':None,'button':None},'outputs':[{'name':'Gate relay','gpio':3,'active_low':True,'enabled':True}],'gpio_unavailable':[],'revision':1,'target':'esp32c3','boot_id':'public-fixture','uptime_ms':10000,'mqtt_status':'not config','fault':False,'storage_error':False,'available_gpio':[3,4,10],'actions':[{'id':1,'name':'Open gate','kind':'pulse','output':'Gate relay','pulse_ms':1000,'topic':'','payload':''},{'id':2,'name':'Notify','kind':'mqtt','topic':'public/test','payload':'recognized'}],'credentials':[{'keypad':k['id'],'generation':1,'method':'Fingerprint','reference':4,'name':'Public finger' if i==0 else 'Other finger','enabled':True,'profile':1,'last_event':1,'last_seen_ms':0} for i,k in enumerate(keypads)],'schedules':[]}
mqtt_config={'enabled':False,'host':'','port':1883,'username':'','tls':False,'password_set':False,'status':'not config'}
def settings_file():
 return {'format':'skac-device-settings','schema':2,'complete':False,'target':'esp32c3','layout':'4m-dev-v2','restore_scopes':['access','wifi','ap','mqtt','auth'],'reference_only_scopes':['touch'],'sections':{'access':access,'network':{'wifi':{'ssid':'Restored network','password_set':True,'ntp_server':'192.168.1.53'},'ap':{'ssid':'Restored AP','password_set':True,'enabled':False}},'mqtt':{'enabled':False,'host':'restored.example','port':1884,'username':'fixture-user','password_set':True,'tls':False},'auth':{'enabled':True,'username':'restored-admin','password_set':True},'touch':{'keypads':[]}}}
def public_access():
 config={k:v for k,v in access.items() if k not in ['available_gpio','gpio_unavailable','boot_id','uptime_ms','mqtt_status','fault','storage_error']}
 config['devices']=[{'id':k['id'],'generation':k['generation'],'suspended':state.get('suspended',{}).get(k['id'],False),**state.get('defaults',{}).get(k['id'],{'default_profile':0,'default_methods':[]})} for k in keypads]
 config['actions']=[]
 for action in access['actions']:
  row={k:v for k,v in action.items() if k not in ['url','headers','body','token','bearer_token']}
  if action.get('kind')=='http':
   row.update({'url':'','headers':'','body':'','secrets_configured':bool(action.get('url') or action.get('headers') or action.get('body') or action.get('token'))})
  config['actions'].append(row)
 return config
def output_status():
 now=time.monotonic()
 if state.get('pulse_until',0) and now>=state['pulse_until']:state['output_on']=False;state['pulse_until']=0
 return {'boot_id':state.get('boot_id','public-fixture'),'revision':access['revision'],'consumed':state.get('consumed',0),'uptime_ms':state.get('uptime_ms',10000),'armed':True,'fault':False,'updating':False,'outputs':[{'name':o['name'],'gpio':o['gpio'],'active_low':o['active_low'],'enabled':o.get('enabled',True),'logical_on':bool(state.get('output_on',False)),'command_known':True,'commanded_high':bool(state.get('output_on',False))!=o['active_low'],'fault':False,'pulse_active':bool(state.get('pulse_until',0)),'pulse_remaining_ms':max(0,(state.get('pulse_until',0)-now)*1000)} for o in access['outputs']]}
class Handler(BaseHTTPRequestHandler):
 def log_message(self,*args):pass
 def do_GET(self):
  state.setdefault('get_counts',{})[self.path]=state.setdefault('get_counts',{}).get(self.path,0)+1
  if self.path in ('/api/wifi/config','/api/wifi/scan'):state.setdefault('wifi_requests',[]).append(self.path)
  if self.path=='/api/access' and state.get('busy_reads',0)>0:
   state['busy_reads']-=1;body=json.dumps({'ok':False,'error':'An HTTPS action is running; retrying shortly'}).encode()
   self.send_response(503);self.send_header('Content-Type','application/json');self.send_header('Content-Length',str(len(body)));self.end_headers();self.wfile.write(body);return
  if self.path=='/api/console/stream':
   self.send_response(200);self.send_header('Content-Type','text/event-stream');self.end_headers()
   try:
    self.wfile.write(b'event: boot\ndata: public-fixture\n\nevent: log\ndata: {"seq":1,"uptime_ms":1000,"text":"Local access services ready"}\n\n');self.wfile.flush()
    last=None
    for _ in range(150):
     current=output_status();signature=json.dumps({**current,'outputs':[{**o,'pulse_remaining_ms':0} for o in current['outputs']]})
     if signature!=last:self.wfile.write(('event: outputs\ndata: '+json.dumps(current)+'\n\n').encode());self.wfile.flush();last=signature
     time.sleep(.2)
   except OSError:pass
   return
  if self.path.split('?',1)[0]=='/':body=(root/'components/web_manager/index.html').read_bytes();kind='text/html'
  elif self.path.split('?',1)[0]=='/wifi-handoff':body=(root/'components/web_manager/wifi-handoff.html').read_bytes();kind='text/html'
  else:
   if state.get('scenario_error') and (self.path in ['/api/access','/api/keypad','/api/mqtt/config'] or self.path.startswith('/api/history')):
    self.send_response(503);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(b'{"ok":false,"error":"Synthetic fixture error: service unavailable."}');return
   if self.path=='/api/access':state['access_reads']=state.get('access_reads',0)+1;data={'config':public_access(),'consumed':state.get('consumed',0),'observations':state.get('observations',[]),'status':{**{k:access[k] for k in ['revision','boot_id','uptime_ms','mqtt_status','fault','storage_error']},**output_status()},'available_gpio':access['available_gpio'],'gpio_unavailable':access['gpio_unavailable']}
   elif self.path=='/api/access/live':state['live_reads']=state.get('live_reads',0)+1;data={'observations':state.get('observations',[]),'status':{**{k:access[k] for k in ['revision','boot_id','uptime_ms','mqtt_status','fault','storage_error']},**output_status()}}
   elif self.path=='/api/access/status':data={'revision':access['revision'],'sequence':state['event'],'boot_id':'public-fixture','capacity':{'credentials':64,'profiles':16,'actions':32},'usage':{'credentials':2,'profiles':len(access['profiles']),'actions':2},'mqtt_status':'up','mqtt':{'queued':3,'submitted':1,'dropped':1},'http':state.get('http_status',{'queued':0,'submitted':0,'responses':0,'failed':0,'dropped':0,'last_action_id':0,'last_event_sequence':0,'last_status':0,'last_outcome':''}),**output_status()}
   elif self.path.startswith('/api/history'):
    from urllib.parse import urlparse,parse_qs
    offset=int(parse_qs(urlparse(self.path).query).get('offset',['0'])[0]);empty=not access['credentials'] and not access['actions'];total=0 if empty else 12;events=[{'id':i+1,'boot_id':'fixture','sequence':i+1,'source':'keypad','keypad':'C0:00:00:00:00:01' if i%2==0 else 'C0:00:00:00:00:02','generation':1,'method':4 if i%2==0 else 3,'reference':1 if i%2==0 else 4,'name':'Front button' if i%2==0 else 'Public finger','decision':1 if i%3 else 2,'actions':'Notify' if i%2==0 else 'Open gate','action_ids_known':True,'action_ids':[2] if i%2==0 else [1],'action_outcomes':[3] if i%2==0 else [1 if i%3 else 0],'uptime_ms':1000*(i+1),'time_valid':True,'wall_time_ms':1795910400000+1000*i} for i in range(offset,min(offset+8,total))];device=parse_qs(urlparse(self.path).query).get('device',[''])[0]
    if device:events=[e for e in events if e['keypad'].replace(':','')==device]
    data={'count':total,'retention':32,'available_retention':[32,64],'next_offset':offset+8 if offset+8<total else 0,'events':events}
   elif self.path in ['/api/keypad','/api/keypad/progress']:
    loading=bool(state['login_at'] and (state.get('login_hold') or time.monotonic()-state['login_at']<1))
    if state['login_at'] and not loading:state['account']=True
    public_events=[] if state.get('scenario_error') else ([{'keypad_id':keypads[0]['id'],'keypad_name':keypads[0]['name'],'method':'Fingerprint','reference':4,'uptime_ms':1000,'verification':'GCM verified','time_valid':True,'wall_time_ms':1795910400000},{'keypad_id':keypads[0]['id'],'keypad_name':keypads[0]['name'],'method':'Lock','reference':None,'uptime_ms':2000,'verification':'GCM verified','time_valid':True,'wall_time_ms':1795910401000}] if keypads else [])
    progress={'account_loading':loading,'pairing':state['pair'],'pair_step':state['step'],'pair_status':'Loading your devices' if loading else state.get('pair_status','')}
    if self.path=='/api/keypad/progress' and state.get('progress_error'):
     self.send_response(500);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(b'{"ok":false,"error":"json error"}');return
    if self.path=='/api/keypad/progress' and (loading or state['pair']):
     data={'progress_only':True,**progress}
    else:
     data={'ready':True,'keypads':[dict(k,suspended=state.get('suspended',{}).get(k['id'],False)) for k in keypads],'paired':bool(keypads),'connected':False,'scanning':state.get('scanning',False),'account_ready':state['account'],'pair_failed':state.get('pair_failed',False),'event_seen':state.get('pair_event_seen',False),'nearby':[{'id':k['id'],'address':k['address'],'name':k['name'],'battery':k['battery']} for k in keypads],'events':public_events,**progress}
   elif self.path=='/api/wifi/scan':
    time.sleep(state.get('delay_wifi_scan',0));data=[{'ssid':'Public test network','rssi':-45}]
   elif self.path=='/api/system':data={'version':'0.1.0+4m-dev-v2','layout':'4m-dev-v2','ota_capacity':1900544,'running_offset':262144}
   elif self.path=='/api/mqtt/config':time.sleep(state.get('delay_mqtt',0));data=mqtt_config
   elif self.path=='/api/settings/export':data=settings_file()
   elif self.path=='/test/state':data=state
   else:
    handoff=state.get('handoff_state')
    status={'wifi':'connecting','ap':True} if handoff=='connecting' else {'wifi':'error','wifi_error_latched':True,'ap':True} if handoff=='failure' else {'wifi':'up','ip':'192.0.2.1','ap':True}
    data={'/api/status':status,'/api/auth/config':{'enabled':False,'username':'','password_set':False},'/api/wifi/config':{'ssid':'Public test network','password_set':True,'ntp_server':state.get('ntp_server','pool.ntp.org'),'timezone':state.get('timezone','UTC0'),'timezone_name':state.get('timezone_name',''),'local_time':'2026-12-06 10:00 +01','synced_ago_s':120},'/api/ap/config':{'ssid':'SKAC-test','enabled':True,'password_set':True}}.get(self.path,{})
   body=json.dumps(data).encode();kind='application/json'
  self.send_response(200);self.send_header('Content-Type',kind);self.end_headers();self.wfile.write(body)
 def do_POST(self):
  data=json.loads(self.rfile.read(int(self.headers.get('Content-Length','0'))) or b'{}');state['posts'].append({'path':self.path,'data':data})
  if self.path=='/api/wifi/config':state['ntp_server']=data['ntp_server'];state['timezone']=data.get('timezone',state.get('timezone','UTC0'));state['timezone_name']=data.get('timezone_name','')
  if self.path=='/test/control':
   if 'event' in data:access['credentials'][0]['last_event']=data['event'];access['credentials'][0]['last_seen_ms']=access['uptime_ms']
   if data.get('consume'):access['credentials'][0]['enabled']=False;data['consumed']=state.get('consumed',0)+1
   if 'sequence' in data:state['event']=data['sequence']
   if 'busy_reads' in data:state['busy_reads']=data['busy_reads']
   if data.get('bump_revision'):access['revision']+=1
   if 'http_action_body' in data:
    target=next((a for a in access['actions'] if a.get('kind')=='http'),None)
    if target:target['body']=data['http_action_body']
   if data.get('mqtt_external_host'):mqtt_config['host']=data['mqtt_external_host'];mqtt_config['username']='current-user'
   state.update(data)
  if self.path=='/test/scenario':
   scenario=data.get('name','populated');state['scenario_error']=False;state['output_on']=False;state['pulse_until']=0;state['handoff_state']=None
   keypads[:]=[{'id':'C0:00:00:00:00:01','address':'C0:00:00:00:00:01','name':'Outside','model':'Keypad Touch','generation':1,'connected':False,'battery':78,'battery_age_ms':1200},{'id':'C0:00:00:00:00:02','address':'C0:00:00:00:00:02','name':'Inside','model':'Keypad Touch','generation':1,'connected':False,'battery':-1,'battery_age_ms':None}]
   access['outputs']=[{'name':'Gate relay','gpio':3,'active_low':True,'enabled':True}];access['schedules']=[];state['consumed']=0;state['suspended']={};state['defaults']={}
   access['profiles']=[{'slot':1,'name':'Open','schedule':0,'actions':[1],'conditions':['ok']},{'slot':2,'name':'Notify','schedule':0,'actions':[2],'conditions':['ok']}]
   access['actions']=[{'id':1,'name':'Open gate','kind':'pulse','output':'Gate relay','pulse_ms':1000,'topic':'','payload':''},{'id':2,'name':'Notify','kind':'mqtt','topic':'public/test','payload':'recognized'}]
   access['credentials']=[{'keypad':keypads[0]['id'],'generation':1,'method':'Fingerprint','reference':4,'name':'Public finger','enabled':True,'profile':1,'last_event':1,'last_seen_ms':0},{'keypad':keypads[0]['id'],'generation':1,'method':'Lock','reference':0,'name':'Front button','enabled':True,'profile':2,'last_event':0,'last_seen_ms':None}]
   if len(keypads)>1:access['credentials'].append({'keypad':keypads[1]['id'],'generation':1,'method':'Fingerprint','reference':4,'name':'Other finger','enabled':True,'profile':1,'last_event':1,'last_seen_ms':0})
   state.update({'account':False,'login_at':0,'login_fail':False,'posts':[],'event':0})
   if scenario=='empty':access['outputs']=[];access['actions']=[];access['credentials']=[];access['profiles']=[];keypads.clear()
   elif scenario=='handoff-connecting':state['handoff_state']='connecting'
   elif scenario=='handoff-failure':state['handoff_state']='failure'
   elif scenario=='long-names':
    for i,k in enumerate(keypads):k['name']=('North entrance keypad with a deliberately long location label ' if i==0 else 'Rear service access keypad with a deliberately long location label ')
    access['outputs'][0]['name']='Main north entrance electromagnetic lock output'
    access['actions'][0]['name']='Unlock north entrance and keep unlocked briefly';access['actions'][0]['output']=access['outputs'][0]['name']
    for c in access['credentials']:c['name']='Fingerprint used by the evening facilities supervisor'
   elif scenario=='error':state['scenario_error']=True;state['login_fail']=True
   elif scenario=='live':state['event']=0
   if scenario=='editor':pass
   self.send_response(200);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(b'{"ok":true}');return
  if self.path=='/api/keypad/account':
   if state['login_fail']:self.send_response(400);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(b'{"ok":false,"error":"Account connection failed. Try again."}');return
   state['login_at']=time.monotonic()
  if self.path=='/api/keypad/pair':state.update(pair=True,step=2,pair_failed=False,pair_status='Discovering keypad services')
  if self.path=='/api/keypad/logout':state['account']=False;state['login_at']=0
  if self.path=='/api/actions/details':
   action=next((a for a in access['actions'] if a['id']==data.get('id')),None)
   if action is None and data.get('id')==9:action={'id':9,'name':'Restored webhook','kind':'http','enabled':False,'url':'','headers':'','body':'','method':'POST','timeout_ms':3000,'token':''}
   if action is None or data.get('revision')!=access['revision']:
    self.send_response(409);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(b'{"ok":false,"error":"Not saved: the configuration changed. Refresh and try again."}');return
   headers=action.get('headers','');auth_mode=action.get('auth_mode','none');token=action.get('token','');lines=headers.splitlines();auth_lines=[i for i,line in enumerate(lines) if line.lstrip().lower().startswith('authorization:')]
   if auth_mode=='none' and auth_lines:
    bearer=[i for i in auth_lines if lines[i].strip().lower().startswith('authorization: bearer ')]
    if len(auth_lines)>1 or (bearer and len(bearer)!=1):
     self.send_response(409);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(b'{"ok":false,"error":"Saved Authorization headers are ambiguous. Resolve them before editing."}');return
    if bearer:
     token=lines[bearer[0]].split(':',1)[1].strip()[7:];headers='\n'.join(line for i,line in enumerate(lines) if i!=bearer[0]);auth_mode='bearer'
   elif auth_mode=='bearer' and auth_lines:
    self.send_response(409);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(b'{"ok":false,"error":"Saved Bearer authentication conflicts with a custom Authorization header."}');return
   result={'id':action['id'],'revision':access['revision'],'name':action['name'],'enabled':action.get('enabled',True),'method':action.get('method','GET'),'timeout_ms':action.get('timeout_ms',3000),'escape_mode':action.get('escape_mode','text'),'url':action.get('url',''),'headers':headers,'body':action.get('body',''),'auth_mode':auth_mode,'token_configured':bool(token)}
   body=json.dumps(result).encode();self.send_response(200);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(body);return
  if self.path=='/api/access':
   if data['revision']!=access['revision']:
    self.send_response(400);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(b'{"ok":false,"error":"Not saved: the configuration changed. Refresh and try again."}');return
   if data['op']=='credential' and data.get('consumed')!=state.get('consumed',0):
    self.send_response(400);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(b'{"ok":false,"error":"Not saved: the configuration changed. Refresh and try again."}');return
   access['revision']+=1
   if data['op']=='suspend_keypad':state.setdefault('suspended',{})[data['keypad']]=data['suspended']
   if data['op']=='schedule':access['schedules']=sorted([v for v in access['schedules'] if v['slot']!=data['slot']]+[{k:data[k] for k in ['slot','name','windows']}],key=lambda v:v['slot'])
   if data['op']=='delete_schedule':access['schedules']=[v for v in access['schedules'] if v['slot']!=data['slot']]
   if data['op']=='credential':
    identity=('keypad','generation','method','reference')
    credential=next((c for c in access['credentials'] if all(c[k]==data[k] for k in identity)),None)
    if credential is None:
     credential={k:data[k] for k in identity}
     access['credentials'].append(credential)
    credential.update({k:data[k] for k in ['name','enabled','profile','single_use'] if k in data})
   if data['op']=='profile':
    slot=data['slot'] or next(s for s in range(1,17) if all(p['slot']!=s for p in access['profiles']))
    access['profiles']=sorted([p for p in access['profiles'] if p['slot']!=slot]+[{'slot':slot,'name':data['name'],'schedule':data.get('schedule',0),'actions':data['actions'],'conditions':data.get('conditions',['ok']*len(data['actions']))}],key=lambda p:p['slot'])
   if data['op']=='delete_profile':access['profiles']=[p for p in access['profiles'] if p['slot']!=data['slot']]
   if data['op']=='default_access':state.setdefault('defaults',{})[data['keypad']]={'default_profile':data['profile'],'default_methods':data['methods']}
   if data['op']=='template':
    if data.get('outputs'):
     self.send_response(400);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(b'{"ok":false,"error":"Board templates do not contain outputs."}');access['revision']-=1;return
    access['board']={k:data[k] for k in ['schema','target','name','gpio','reserved_gpio','led','button']};access['available_gpio']=[p for p in data['gpio'] if p not in data['reserved_gpio'] and all(not data.get(role) or data[role]['gpio']!=p for role in ['led','button'])]
   if data['op']=='output':
    row={'name':data['name'],'gpio':data['gpio'],'active_low':data['active_low'],'enabled':data.get('enabled',True)}
    if data.get('original'):
     access['outputs']=[row if o['name']==data['original'] else o for o in access['outputs']]
     for a in access['actions']:
      if a.get('output')==data['original']:a['output']=row['name']
    else:access['outputs'].append(row)
   if data['op']=='delete_output':access['outputs']=[o for o in access['outputs'] if o['name']!=data['name']]
   if data['op']=='delete_action':access['actions']=[a for a in access['actions'] if a['id']!=data['id']]
   if data['op']=='action':
    row={k:v for k,v in data.items() if k not in ['revision','op','bearer_token']}
    if not row['id']:row['id']=max(a['id'] for a in access['actions'])+1;previous={};access['actions'].append(row)
    else:previous=next((a for a in access['actions'] if a['id']==row['id']),{})
    if row.get('kind')=='http':
     row['token']='' if row.get('auth_mode')=='none' else data.get('bearer_token',previous.get('token',''))
     if row.get('auth_mode')=='bearer' and not row['token']:
      lines=previous.get('headers','').splitlines();legacy=[line for line in lines if line.lstrip().lower().startswith('authorization: bearer ')]
      if len(legacy)==1:row['token']=legacy[0].split(':',1)[1].strip()[7:]
     row.pop('headers',None)
     row['headers']=data.get('headers','')
    if not row['id']:pass
    else:access['actions']=[row if a['id']==row['id'] else a for a in access['actions']]
  if self.path=='/api/actions/test':
   action=next(a for a in access['actions'] if a['id']==data['id']);kind=action['kind'];state['event']+=1
   if kind=='pulse':state['output_on']=True;state['pulse_until']=time.monotonic()+action['pulse_ms']/1000
   if kind=='on':state['output_on']=True;state['pulse_until']=0
   if kind=='off':state['output_on']=False;state['pulse_until']=0
   if kind=='toggle':state['output_on']=not state.get('output_on',False);state['pulse_until']=0

   if kind=='http':state['http_status']={'queued':1,'submitted':1,'responses':1,'failed':0,'dropped':0,'last_action_id':action['id'],'last_event_sequence':state['event'],'last_status':204,'last_outcome':'response'}
   reply={'ok':True,'saved_action':True,'success':True,'id':action['id'],'revision':access['revision'],'outcome':7 if kind=='http' else 3 if kind=='mqtt' else 1,'sequence':state['event'],'history_recorded':True}
   body=json.dumps(reply).encode();self.send_response(200);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(body);return
  if self.path=='/api/mqtt/config':mqtt_config.update({k:v for k,v in data.items() if k!='password'});mqtt_config['password_set']=bool(data.get('password')) or mqtt_config.get('password_set',False)
  body=b'{"ok":true}';self.send_response(200);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(body)
server=ThreadingHTTPServer(('127.0.0.1',0),Handler)
print(server.server_port,flush=True)
server.serve_forever()
