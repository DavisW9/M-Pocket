#!/usr/bin/env python3
"""Private stdin/stdout JSON transport for m pocket. Never logs credentials."""
import base64
import hashlib
import html
import http.client
import io
import ipaddress
import socket
from html.parser import HTMLParser
import json
import os
from pathlib import Path
import re
import secrets
import ssl
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
from email.utils import parsedate_to_datetime

RELAY = 'https://pocket-mastodon-callback.davforge.workers.dev'
SCOPES = 'read:statuses read:search read:favourites read:notifications read:accounts read:follows write:statuses write:favourites write:follows write:bookmarks'
MAX_RESPONSE = 2 * 1024 * 1024
CACHE_MAX_AGE = 7 * 24 * 60 * 60
CACHE_MAX_POSTS = 20

class Problem(Exception):
    def __init__(self, message, status=0, retry=0):
        super().__init__(message)
        self.status, self.retry = status, retry

class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None

def hostname(value):
    try:
        host = value.strip().lower().encode('idna').decode('ascii')
    except (ValueError, UnicodeError, AttributeError):
        raise Problem('Enter a valid server hostname.')
    if len(host)>253 or not re.fullmatch(r'(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z]{2,63}',host):
        raise Problem('Use a hostname, without https:// or a path.')
    return host

def retry_delay(value):
    try: return max(1, min(86400, int(value)))
    except (ValueError, TypeError):
        try: return max(1, min(86400, int(parsedate_to_datetime(value).timestamp()-time.time())))
        except (ValueError, TypeError, AttributeError): return 60

class Http:
    def __init__(self):
        self.opener=urllib.request.build_opener(NoRedirect(),urllib.request.HTTPSHandler(context=ssl.create_default_context()))
    def request(self, url, method='GET', token='', form=None, payload=None):
        if not url.startswith('https://'): raise Problem('HTTPS is required.')
        headers={'Accept':'application/json','User-Agent':'m-pocket/0.4.0-beta1'}
        if token: headers['Authorization']='Bearer '+token
        body=None
        if form is not None:
            body=urllib.parse.urlencode(form,doseq=True).encode();headers['Content-Type']='application/x-www-form-urlencoded'
        if payload is not None:
            body=json.dumps(payload).encode();headers['Content-Type']='application/json'
        try:
            with self.opener.open(urllib.request.Request(url,data=body,headers=headers,method=method),timeout=15) as res:
                raw=res.read(MAX_RESPONSE+1)
                if len(raw)>MAX_RESPONSE: raise Problem('Server response is too large.')
                return res.status,json.loads(raw)
        except urllib.error.HTTPError as error:
            delay=retry_delay(error.headers.get('Retry-After')) if error.code==429 else 0
            raise Problem('Too many requests. Wait and retry.' if error.code==429 else 'Server returned HTTP '+str(error.code)+'.',error.code,delay)
        except (urllib.error.URLError,TimeoutError,OSError): raise Problem('Connection failed. Check Wi-Fi and try again.')
        except (ValueError, UnicodeError): raise Problem('Invalid server response.')

    def image(self,url,redirects=0):
        try:
            if redirects>3:raise ValueError()
            parsed=urllib.parse.urlsplit(url)
            if parsed.scheme!='https' or not parsed.hostname or parsed.username or parsed.password or parsed.port not in (None,443):raise ValueError()
            addresses=socket.getaddrinfo(parsed.hostname,443,type=socket.SOCK_STREAM)
            if not addresses or any(not ipaddress.ip_address(a[4][0]).is_global for a in addresses):raise ValueError()
            class PinnedHTTPS(http.client.HTTPSConnection):
                def connect(self):
                    raw=socket.create_connection((addresses[0][4][0],443),self.timeout)
                    try:self.sock=self._context.wrap_socket(raw,server_hostname=self.host)
                    except Exception:raw.close();raise
            conn=PinnedHTTPS(parsed.hostname,timeout=15,context=ssl.create_default_context())
            try:
                path=urllib.parse.urlunsplit(('', '', parsed.path or '/',parsed.query,''))
                conn.request('GET',path,headers={'Accept':'image/*','User-Agent':'m-pocket/0.4.0-beta1'})
                res=conn.getresponse()
                if res.status in (301,302,303,307,308):
                    location=res.getheader('Location')
                    if not location:raise Problem('Could not load image.')
                    return self.image(urllib.parse.urljoin(url,location),redirects+1)
                if res.status!=200:raise Problem('Could not load image.')
                data=res.read(4*1024*1024+1)
            finally:conn.close()
            if len(data)>4*1024*1024:raise Problem('Image is too large.')
            return data
        except (ValueError,OSError,urllib.error.URLError,http.client.HTTPException):raise Problem('Could not load image.')

class PlainText(HTMLParser):
    def __init__(self):super().__init__(convert_charrefs=True);self.parts=[]
    def handle_starttag(self,tag,attrs):
        if tag=='br':self.parts.append('\n')
    def handle_endtag(self,tag):
        if tag in ('p','li','blockquote'):self.parts.append('\n')
    def handle_data(self,data):self.parts.append(data)
    @classmethod
    def convert(cls,value):
        p=cls();p.feed(value if isinstance(value,str) else '')
        # The built-in screen fonts lack typographic apostrophes.
        return ''.join(p.parts).strip().translate(str.maketrans({'\u2018': "'", '\u2019': "'", '\u02bc': "'"}))

def posts_from(data):
    if not isinstance(data,list):raise Problem('Invalid timeline response.')
    result=[]
    for original in data:
        if not isinstance(original,dict) or not isinstance(original.get('id'),str):continue
        post=original.get('reblog') if isinstance(original.get('reblog'),dict) else original
        account=post.get('account') if isinstance(post.get('account'),dict) else {}
        acct=account.get('acct') if isinstance(account.get('acct'),str) else ''
        name=account.get('display_name') or acct
        if not isinstance(name,str):name=acct
        text=PlainText.convert(post.get('content'))
        warning=post.get('spoiler_text')
        warning=warning.strip()[:512] if isinstance(warning,str) else ''
        media=post.get('media_attachments',[])
        images=sum(1 for m in media[:16] if isinstance(m,dict) and m.get('type')=='image') if isinstance(media,list) else 0
        if images:text+='\n[M View image]'
        counts={}
        for src,dst in (('replies_count','replies'),('reblogs_count','boosts'),('favourites_count','favourites')):
            value=post.get(src);counts[dst]=max(0,min(value,2147483647)) if isinstance(value,int) and not isinstance(value,bool) else 0
        target=post.get('id') if isinstance(post.get('id'),str) else original['id']
        visibility=post.get('visibility') if post.get('visibility') in ('public','unlisted','private','direct') else 'unknown'
        result.append({'id':original['id'],'target':target,'acct':acct,'visibility':visibility,'warning':warning,'images':images,'boosted':post.get('reblogged') is True,'favourited':post.get('favourited') is True,'bookmarked':post.get('bookmarked') is True,'account_id':str(account.get('id','')),'title':name+' @'+acct,'body':text[:8192] + ('\n[Long post truncated]' if len(text)>8192 else ''),**counts})
    return result

class Client:
    def __init__(self, config_dir=None, http=None):
        self.directory=Path(config_dir or os.environ.get('XDG_CONFIG_HOME',str(Path.home()/'.config')))/('m-pocket-test' if os.environ.get('M_POCKET_TEST') == '1' else 'm-pocket')
        self.directory.mkdir(mode=0o700,parents=True,exist_ok=True)
        self.directory.chmod(0o700)
        self.http=http or Http();self.token='';self.auth=None;self.retry_at=0;self.poll_failures=0
        self.prefs=self.load('preferences.json',{'dark':False,'large':False,'server':'mastodon.social'})
        try:self.server=hostname(self.prefs.get('server','mastodon.social'))
        except Problem:self.server='mastodon.social'
        saved=self.load('session.json',{})
        candidate=saved.get('token','')
        if saved.get('server')==self.server and isinstance(candidate,str) and re.fullmatch(r'[A-Za-z0-9._~+/=-]{1,4096}',candidate):self.token=candidate
        self.prune_timeline_cache()
    def load(self,name,default):
        try:
            value=json.loads((self.directory/name).read_text())
            return value if isinstance(value,dict) else default
        except (OSError,ValueError):return default
    def save(self,name,value):
        fd,path=tempfile.mkstemp(prefix='.write-',dir=self.directory)
        try:
            with os.fdopen(fd,'w') as stream:json.dump(value,stream);stream.flush();os.fsync(stream.fileno())
            os.replace(path,self.directory/name)
        finally:
            if os.path.exists(path):os.unlink(path)
    def prune_timeline_cache(self):
        cached=self.load('timeline-cache.json',{})
        stamp=cached.get('refreshed',0)
        if cached and (not self.token or cached.get('identity')!=self.cache_identity() or not isinstance(stamp,(int,float)) or not 0<=time.time()-stamp<=CACHE_MAX_AGE):
            try:(self.directory/'timeline-cache.json').unlink(missing_ok=True)
            except OSError:pass
    def clear_timeline_cache(self):
        try:
            (self.directory/'timeline-cache.json').unlink(missing_ok=True)
            (self.directory/'last-read.json').unlink(missing_ok=True)
        except OSError:raise Problem('Could not clear offline timeline.')
    def cache_identity(self):
        return hashlib.sha256((self.server+'\0'+self.token).encode()).hexdigest()
    def remember(self,candidate):
        if candidate != self.token:self.clear_timeline_cache()
        try:self.save('session.json',{'server':self.server,'token':candidate})
        except OSError:raise Problem('Could not save login on device.')
        self.token=candidate
    def forget(self):
        self.clear_timeline_cache()
        try:(self.directory/'session.json').unlink(missing_ok=True)
        except OSError:raise Problem('Could not remove saved login.')
        self.token=''
    def mastodon(self,path,**kwargs):
        if time.monotonic()<self.retry_at:raise Problem('Wait '+str(int(self.retry_at-time.monotonic())+1)+'s before retrying.')
        try:return self.http.request('https://'+self.server+path,**kwargs)
        except Problem as error:
            if error.status==429:self.retry_at=time.monotonic()+error.retry
            raise
    def cancel(self):
        auth,self.auth=self.auth,None
        if auth and auth.get('poll_secret'):
            try:self.http.request(RELAY+'/sessions/'+auth['state'],method='DELETE',token=auth['poll_secret'])
            except Problem:pass
        self.poll_failures=0
    def login(self):
        self.cancel()
        _,metadata=self.mastodon('/.well-known/oauth-authorization-server')
        if not isinstance(metadata,dict) or 'S256' not in metadata.get('code_challenge_methods_supported',[]):
            raise Problem('Server needs PKCE S256. Use an access token.')
        redirect=RELAY+'/callback';key=self.server+'|'+redirect+'|'+SCOPES
        registry=self.load('registrations.json',{});registration=registry.get(key)
        if not isinstance(registration,dict) or not all(isinstance(registration.get(k),str) and registration[k] for k in ('client_id','client_secret')):
            _,registration=self.mastodon('/api/v1/apps',method='POST',form={'client_name':'m pocket','redirect_uris':redirect,'scopes':SCOPES})
            if not isinstance(registration,dict) or not all(isinstance(registration.get(k),str) and registration[k] for k in ('client_id','client_secret')):raise Problem('Could not register the application.')
            registry[key]={k:registration[k] for k in ('client_id','client_secret')};self.save('registrations.json',registry)
        verifier=secrets.token_hex(32);state=secrets.token_hex(32)
        challenge=base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).decode().rstrip('=')
        try:status,pairing=self.http.request(RELAY+'/sessions',method='POST',payload={'state':state,'server':self.server,'client_id':registration['client_id'],'challenge':challenge,'search':True,'favourites':True,'v03':True,'bookmarks':True})
        except Problem: return {'fallback':True,'message':'QR service unavailable. Use an access token.'}
        if status!=201 or not isinstance(pairing,dict) or not isinstance(pairing.get('poll_secret'),str):return {'fallback':True,'message':'QR service unavailable. Use an access token.'}
        self.auth={**registration,'verifier':verifier,'state':state,'poll_secret':pairing['poll_secret'],'expires':time.monotonic()+600}
        return {'qr':RELAY+'/s/'+state,'interval':3}
    def poll(self):
        auth=self.auth
        if not auth or time.monotonic()>auth['expires']:
            self.cancel();return {'fallback':True,'message':'Sign-in expired. Retry or use a token.'}
        try:
            status,value=self.http.request(RELAY+'/sessions/'+auth['state'],token=auth['poll_secret'])
        except Problem:
            self.poll_failures+=1
            if self.poll_failures>=3:self.cancel();return {'fallback':True,'message':'QR service unavailable. Use a token.'}
            return {'pending':True,'interval':10}
        self.poll_failures=0
        if status==202:return {'pending':True,'interval':3}
        if not isinstance(value,dict) or value.get('state')!=auth['state']:
            self.cancel();raise Problem('Invalid callback. Please sign in again.')
        if value.get('error'):
            self.cancel();raise Problem('Access was not approved.')
        code=value.get('code')
        if not isinstance(code,str) or not code or len(code)>2048:self.cancel();raise Problem('Invalid authorization response.')
        try:
            _,response=self.mastodon('/oauth/token',method='POST',form={'grant_type':'authorization_code','client_id':auth['client_id'],'client_secret':auth['client_secret'],'redirect_uri':RELAY+'/callback','code':code,'code_verifier':auth['verifier']})
            candidate=response.get('access_token') if isinstance(response,dict) else None
            if not isinstance(candidate,str) or not candidate:raise Problem('Server did not return an access token.')
            self.remember(candidate)
        finally:self.cancel()
        return {'authenticated':True}
    def manual(self,value):
        candidate=value.strip() if isinstance(value,str) else ''
        if not re.fullmatch(r'[A-Za-z0-9._~+/=-]{1,4096}',candidate):raise Problem('Enter a valid access token.')
        _,data=self.mastodon('/api/v1/timelines/home?limit=1',token=candidate)
        posts_from(data)
        self.remember(candidate)
        return {'authenticated':True}
    def handle(self,command):
        op=command.get('op')
        if op=='prefs':return {'prefs':{**self.prefs,'server':self.server},'authenticated':bool(self.token)}
        if op=='save_prefs':
            color=command.get('color',self.prefs.get('color',5))
            if not isinstance(color,int) or isinstance(color,bool) or not 0<=color<=5:raise Problem('Invalid theme color.')
            cache_enabled=command.get('cache_enabled',self.prefs.get('cache_enabled',True))
            if not isinstance(cache_enabled,bool):raise Problem('Invalid offline setting.')
            if not cache_enabled:self.clear_timeline_cache()
            self.prefs.update(dark=bool(command.get('dark',self.prefs.get('dark',False))),large=bool(command.get('large',self.prefs.get('large',False))),color=color,reduce_animations=bool(command.get('reduce_animations',self.prefs.get('reduce_animations',False))),focus=bool(command.get('focus',self.prefs.get('focus',False))),cache_enabled=cache_enabled,server=self.server);self.save('preferences.json',self.prefs);return {}
        if op=='cache_info':
            self.prune_timeline_cache()
            cache=self.load('timeline-cache.json',{})
            owned=bool(self.token and cache.get('identity')==self.cache_identity())
            posts=cache.get('posts',[]) if owned else []
            stamp=cache.get('refreshed',0) if owned else 0
            return {'enabled':self.prefs.get('cache_enabled',True),'count':min(len(posts),CACHE_MAX_POSTS) if isinstance(posts,list) else 0,'refreshed':time.strftime('%Y-%m-%d %H:%M',time.localtime(stamp)) if isinstance(stamp,(int,float)) and stamp>0 else ''}
        if op=='clear_cache':self.clear_timeline_cache();return {'cleared':True}
        if op=='server':
            host=hostname(command.get('server',''))
            if host==self.server:return {'server':host,'unchanged':True}
            self.cancel();self.forget();self.server=host;self.retry_at=0;self.prefs['server']=host;self.save('preferences.json',self.prefs);return {'server':host}
        if op=='login':return self.login()
        if op=='poll':return self.poll()
        if op=='cancel':self.cancel();return {}
        if op=='token':return self.manual(command.get('token',''))
        if op=='logout':self.cancel();self.forget();return {'signed_out':True}
        if op=='image':
            target=command.get('target','');index=command.get('index',0)
            if not isinstance(target,str) or not re.fullmatch(r'[0-9]{1,40}',target) or not isinstance(index,int) or isinstance(index,bool) or not 0<=index<16:raise Problem('Invalid image request.')
            _,post=self.mastodon('/api/v1/statuses/'+target,token=self.token)
            media=post.get('media_attachments',[]) if isinstance(post,dict) else []
            images=[m for m in media[:16] if isinstance(m,dict) and m.get('type')=='image'] if isinstance(media,list) else []
            if index>=len(images):raise Problem('Image is no longer available.')
            url=images[index].get('preview_url') or images[index].get('url')
            if not isinstance(url,str):raise Problem('Image is unavailable.')
            try:
                from PIL import Image, ImageOps
                Image.MAX_IMAGE_PIXELS=16000000
                with Image.open(io.BytesIO(self.http.image(url))) as im:
                    if im.width*im.height>16000000:raise Problem('Image is too large.')
                    # JPEG can decode at reduced resolution. A square bound keeps
                    # enough detail for both normal and EXIF-rotated images;
                    # formats without draft support retain their normal decoding.
                    if im.format=='JPEG':im.draft('RGB',(320,320))
                    im=ImageOps.exif_transpose(im);im.thumbnail((320,138));im=im.convert('RGB')
                    rgb=bytearray()
                    samples=iter(im.tobytes())
                    for r,g,b in zip(samples,samples,samples):
                        value=((r>>3)<<11)|((g>>2)<<5)|(b>>3);rgb.extend((value&255,value>>8))
                    return {'width':im.width,'height':im.height,'pixels':base64.b64encode(rgb).decode(),'index':index,'count':len(images)}
            except ImportError:raise Problem('Image support is not installed.')
            except (OSError,ValueError,Image.DecompressionBombError):raise Problem('Could not decode image.')
        if op=='feed':
            home=bool(command.get('home',True))
            if home and not self.token:raise Problem('Sign in to read your home feed.')
            query={'limit':'20'}
            if not home:query['local']='true'
            if command.get('max_id'):
                cursor=command['max_id']
                if not isinstance(cursor,str) or not re.fullmatch(r'[0-9]{1,40}',cursor):raise Problem('Invalid feed cursor.')
                query['max_id']=cursor
            try:
                _,data=self.mastodon('/api/v1/timelines/'+('home' if home else 'public')+'?'+urllib.parse.urlencode(query),token=self.token)
            except Problem as error:
                if home and self.token and self.prefs.get('cache_enabled',True) and not command.get('max_id') and str(error)=='Connection failed. Check Wi-Fi and try again.':
                    self.prune_timeline_cache()
                    cached=self.load('timeline-cache.json',{})
                    stamp=cached.get('refreshed',0)
                    if cached.get('identity')==self.cache_identity() and isinstance(stamp,(int,float)) and 0<=time.time()-stamp<=CACHE_MAX_AGE and isinstance(cached.get('posts'),list):
                        return {'posts':cached['posts'][:CACHE_MAX_POSTS], 'offline':True, 'refreshed':time.strftime('%Y-%m-%d %H:%M',time.localtime(stamp))}
                raise
            posts=posts_from(data)
            if home and self.token and self.prefs.get('cache_enabled',True) and not command.get('max_id'):
                try:self.save('timeline-cache.json',{'identity':self.cache_identity(),'refreshed':time.time(),'posts':posts[:CACHE_MAX_POSTS]})
                except OSError:pass
            return {'posts':posts, 'offline':False}
        if op=='search':
            if not self.token:raise Problem('Sign in to search.')
            query=command.get('query','')
            if not isinstance(query,str) or not query.strip() or len(query)>200:raise Problem('Enter a search of 1-200 characters.')
            params=urllib.parse.urlencode({'q':query.strip(),'type':'statuses','limit':'20','resolve':'false'})
            try:_,data=self.mastodon('/api/v2/search?'+params,token=self.token)
            except Problem as error:
                if error.status==403:raise Problem('Search permission needed. Sign in again.',403)
                raise
            if not isinstance(data,dict):raise Problem('Invalid search response.')
            return {'posts':posts_from(data.get('statuses',[]))}
        if op=='notifications':
            if not self.token:raise Problem('Sign in to view notifications.')
            _,data=self.mastodon('/api/v1/notifications?limit=20',token=self.token)
            if not isinstance(data,list):raise Problem('Invalid notifications response.')
            notifications=[]
            for item in data:
                if not isinstance(item,dict):continue
                kind=item.get('type','')
                if kind not in ('mention','status','follow','follow_request','reblog','favourite'):continue
                account=item.get('account') if isinstance(item.get('account'),dict) else {}
                status=item.get('status') if isinstance(item.get('status'),dict) else {}
                notifications.append({'type':kind,'account':str(account.get('acct',''))[:200], 'body':PlainText.convert(status.get('content'))[:1000], 'target':str(status.get('id',''))})
            return {'notifications':notifications}
        if op=='account_search':
            if not self.token:raise Problem('Sign in to search accounts.')
            query=command.get('query','')
            if not isinstance(query,str) or not query.strip() or len(query)>200:raise Problem('Enter a search of 1-200 characters.')
            params=urllib.parse.urlencode({'q':query.strip(),'type':'accounts','limit':'20','resolve':'false'})
            _,data=self.mastodon('/api/v2/search?'+params,token=self.token)
            if not isinstance(data,dict) or not isinstance(data.get('accounts',[]),list):raise Problem('Invalid search response.')
            accounts=[]
            for a in data.get('accounts',[]):
                if isinstance(a,dict) and isinstance(a.get('id'),str):accounts.append({'id':a['id'],'acct':str(a.get('acct',''))[:200],'name':str(a.get('display_name') or a.get('acct',''))[:200],'note':PlainText.convert(a.get('note'))[:1000]})
            return {'accounts':accounts}
        if op in ('profile','follow','unfollow'):
            if not self.token:raise Problem('Sign in to manage follows.')
            target=command.get('target','')
            if not isinstance(target,str) or not re.fullmatch(r'[0-9]{1,40}',target):raise Problem('Invalid account ID.')
            if op=='profile':
                _,account=self.mastodon('/api/v1/accounts/'+target,token=self.token)
                _,relations=self.mastodon('/api/v1/accounts/relationships?'+urllib.parse.urlencode({'id[]':target}),token=self.token)
                if not isinstance(account,dict) or not isinstance(relations,list) or not relations or not isinstance(relations[0],dict):raise Problem('Invalid account response.')
                counts={}
                for field in ('followers_count','following_count','statuses_count'):
                    value=account.get(field);counts[field]=max(0,min(value,2147483647)) if isinstance(value,int) and not isinstance(value,bool) else None
                return {'account_id':target,'name':str(account.get('display_name') or account.get('acct',''))[:200],'acct':str(account.get('acct',''))[:200],'note':PlainText.convert(account.get('note'))[:1000],'following':relations[0].get('following') is True,'requested':relations[0].get('requested') is True,**counts}
            _,relation=self.mastodon('/api/v1/accounts/'+target+'/'+op,method='POST',token=self.token)
            if not isinstance(relation,dict):raise Problem('Invalid follow response.')
            return {'following':relation.get('following') is True,'requested':relation.get('requested') is True}
        if op=='profile_posts':
            if not self.token:raise Problem('Sign in to view profile posts.')
            target=command.get('target','')
            if not isinstance(target,str) or not re.fullmatch(r'[0-9]{1,40}',target):raise Problem('Invalid account ID.')
            _,data=self.mastodon('/api/v1/accounts/'+target+'/statuses?limit=20',token=self.token)
            return {'posts':posts_from(data)}
        if op in ('post_owner','edit_source','edit','delete'):
            if not self.token:raise Problem('Sign in to manage posts.')
            target=command.get('target','')
            if not isinstance(target,str) or not re.fullmatch(r'[0-9]{1,40}',target):raise Problem('Invalid post ID.')
            _,me=self.mastodon('/api/v1/accounts/verify_credentials',token=self.token)
            _,post=self.mastodon('/api/v1/statuses/'+target,token=self.token)
            if not isinstance(me,dict) or not isinstance(post,dict) or not isinstance(post.get('account'),dict) or not me.get('id') or me.get('id')!=post['account'].get('id'):raise Problem('You can only change your own posts.')
            if op=='post_owner':return {'owner':True}
            if op in ('edit_source','edit') and post.get('poll'):raise Problem('Editing posts with polls is not supported.')
            if op=='edit_source':
                _,source=self.mastodon('/api/v1/statuses/'+target+'/source',token=self.token)
                if not isinstance(source,dict) or not isinstance(source.get('text'),str):raise Problem('Cannot retrieve editable post.')
                return {'text':source['text'],'warning':source.get('spoiler_text','')}
            if op=='delete':
                self.mastodon('/api/v1/statuses/'+target,method='DELETE',token=self.token)
                return {'deleted':True}
            text=command.get('text','');warning=command.get('warning','')
            if not isinstance(text,str) or not text.strip() or len(text)>500 or not isinstance(warning,str) or len(warning)>500:raise Problem('Use 1-500 characters for the post.')
            form={'status':text,'spoiler_text':warning,'sensitive':'true' if warning or post.get('sensitive') else 'false'}
            if isinstance(post.get('language'),str) and post['language']:form['language']=post['language']
            media=post.get('media_attachments',[])
            if not isinstance(media,list) or any(not isinstance(item,dict) or not isinstance(item.get('id'),str) for item in media):raise Problem('Could not preserve post attachments.')
            if media:form['media_ids[]']=[item['id'] for item in media]
            self.mastodon('/api/v1/statuses/'+target,method='PUT',token=self.token,form=form)
            return {'edited':True}
        if op=='favourites':
            if not self.token:raise Problem('Sign in to view favorites.')
            try:_,data=self.mastodon('/api/v1/favourites?limit=20',token=self.token)
            except Problem as error:
                if error.status==403:raise Problem('Favorites permission needed. Sign in again.',403)
                raise
            return {'posts':posts_from(data)}
        if op=='thread':
            if not self.token:raise Problem('Sign in to view conversations.')
            target=command.get('target','')
            if not isinstance(target,str) or not re.fullmatch(r'[0-9]{1,40}',target):raise Problem('Invalid post ID.')
            _,post=self.mastodon('/api/v1/statuses/'+target,token=self.token)
            _,context=self.mastodon('/api/v1/statuses/'+target+'/context',token=self.token)
            if not isinstance(post,dict) or not isinstance(context,dict):raise Problem('Invalid conversation response.')
            ancestors=context.get('ancestors',[]);descendants=context.get('descendants',[])
            if not isinstance(ancestors,list) or not isinstance(descendants,list):raise Problem('Invalid conversation response.')
            ancestors=ancestors[-100:]
            return {'posts':posts_from(ancestors+[post]+descendants[:199-len(ancestors)]),'target':target}
        if op=='favourite':
            if not self.token:raise Problem('Sign in before liking.')
            target=command.get('target','')
            if not isinstance(target,str) or not re.fullmatch(r'[0-9]{1,40}',target):raise Problem('Invalid post ID.')
            try:
                _,result=self.mastodon('/api/v1/statuses/'+target+('/unfavourite' if command.get('undo') is True else '/favourite'),method='POST',token=self.token)
            except Problem as error:
                if error.status==403:raise Problem('Like permission needed. Sign in again.',403)
                raise
            if not isinstance(result,dict) or not isinstance(result.get('favourited'),bool):raise Problem('Invalid like response.')
            count=result.get('favourites_count',0)
            return {'favourited':result['favourited'],'target':target,'favourites':max(0,count) if isinstance(count,int) and not isinstance(count,bool) else 0}
        if op=='bookmark':
            if not self.token:raise Problem('Sign in before bookmarking.')
            target=command.get('target','')
            if not isinstance(target,str) or not re.fullmatch(r'[0-9]{1,40}',target):raise Problem('Invalid post ID.')
            try:_,result=self.mastodon('/api/v1/statuses/'+target+('/unbookmark' if command.get('undo') is True else '/bookmark'),method='POST',token=self.token)
            except Problem as error:
                if error.status==403:raise Problem('Bookmark permission unavailable.',403)
                raise
            if not isinstance(result,dict) or not isinstance(result.get('bookmarked'),bool):raise Problem('Invalid bookmark response.')
            return {'target':target,'bookmarked':result['bookmarked']}
        if op=='boost':
            if not self.token:raise Problem('Sign in before boosting.')
            target=command.get('target','')
            if not isinstance(target,str) or not re.fullmatch(r'[0-9]{1,40}',target):raise Problem('Invalid post ID.')
            undo=command.get('undo') is True
            _,result=self.mastodon('/api/v1/statuses/'+target+('/unreblog' if undo else '/reblog'),method='POST',token=self.token)
            if not isinstance(result,dict):raise Problem('Invalid boost response.')
            return {'boosted':result.get('reblogged') is True,'target':target,'boosts':result.get('reblogs_count',0)}
        if op=='publish':
            if not self.token:raise Problem('Sign in before posting.')
            text=command.get('text','')
            if not isinstance(text,str) or not text.strip() or len(text)>500:raise Problem('Use 1-500 characters.')
            form={'status':text,'visibility':'public'}
            if command.get('reply_to'):
                target=command['reply_to'];visibility=command.get('visibility','')
                if not isinstance(target,str) or not re.fullmatch(r'[0-9]{1,40}',target) or visibility not in ('public','unlisted','private','direct'):raise Problem('Invalid reply target.')
                form.update(in_reply_to_id=target,visibility=visibility)
            self.mastodon('/api/v1/statuses',method='POST',token=self.token,form=form)
            return {'published':True}
        raise Problem('Unknown operation.')

def main():
    client=Client()
    for line in sys.stdin:
        request_id=None
        try:
            if len(line)>32768:raise Problem('Request too large.')
            command=json.loads(line)
            if not isinstance(command,dict):raise Problem('Invalid request.')
            request_id=command.get('id');result=client.handle(command)
            result.update(id=request_id,ok=True)
        except Problem as error:result={'id':request_id,'ok':False,'error':str(error),'status':error.status,'retry':error.retry}
        except Exception:result={'id':request_id,'ok':False,'error':'Could not complete the request.'}
        print(json.dumps(result,ensure_ascii=True),flush=True)

if __name__=='__main__':main()
