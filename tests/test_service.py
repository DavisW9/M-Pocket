import importlib.util
import base64
import io
import json
import os
from pathlib import Path
import tempfile
import time
import unittest

spec=importlib.util.spec_from_file_location('service',Path(__file__).parents[1]/'src/service.py')
s=importlib.util.module_from_spec(spec);spec.loader.exec_module(s)
class FakeHttp:
    def __init__(self):self.calls=[];self.responses=[]
    def request(self,url,**kwargs):
        self.calls.append((url,kwargs))
        result=self.responses.pop(0)
        if isinstance(result,Exception):raise result
        return result
class ServiceTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.http=FakeHttp();self.client=s.Client(self.tmp.name,self.http)
    def tearDown(self):self.tmp.cleanup()
    def login(self):
        self.http.responses=[(200,{'code_challenge_methods_supported':['S256']})]
        if not (self.client.directory/'registrations.json').exists():self.http.responses.append((200,{'client_id':'client','client_secret':'SECRET'}))
        self.http.responses.append((201,{'poll_secret':'b'*64}))
        return self.client.login()
    def test_qr_callback_pkce_and_secret_boundaries(self):
        qr=self.login();auth=dict(self.client.auth)
        self.assertEqual(qr['qr'],s.RELAY+'/s/'+auth['state'])
        relay_payload=self.http.calls[2][1]['payload']
        self.assertEqual(len(relay_payload['challenge']),43)
        self.assertNotIn('SECRET',json.dumps(relay_payload));self.assertNotIn(auth['verifier'],json.dumps(relay_payload))
        self.http.responses=[(200,{'state':auth['state'],'code':'fake-code'}),(200,{'access_token':'ACCESS'}),(200,{'ok':True})]
        self.assertTrue(self.client.poll()['authenticated'])
        exchange=self.http.calls[-2]
        self.assertEqual(exchange[0],'https://mastodon.social/oauth/token')
        self.assertEqual(exchange[1]['form']['code_verifier'],auth['verifier'])
        self.assertEqual(self.client.token,'ACCESS');self.assertIsNone(self.client.auth)
        self.assertEqual(os.stat(self.client.directory/'session.json').st_mode&0o777,0o600)
        self.assertEqual(s.Client(self.tmp.name,self.http).token,'ACCESS')
        self.assertNotIn('ACCESS',(self.client.directory/'registrations.json').read_text())
    def test_bookmark_scope_is_registered_and_explicitly_requested(self):
        self.login()
        registration=[kwargs for url,kwargs in self.http.calls if url.endswith('/api/v1/apps')]
        self.assertEqual(len(registration),1)
        self.assertIn('write:bookmarks',registration[0]['form']['scopes'].split())
        pairing=[kwargs for url,kwargs in self.http.calls if url.endswith('/sessions')]
        self.assertEqual(len(pairing),1)
        self.assertIs(pairing[0]['payload'].get('bookmarks'),True)
        self.assertNotIn('client_secret',pairing[0]['payload'])

    def test_callback_wrong_state_never_exchanges(self):
        self.login();self.http.responses=[(200,{'state':'wrong','code':'bad'}),(200,{'ok':True})]
        with self.assertRaises(s.Problem):self.client.poll()
        self.assertFalse(any('/oauth/token' in url for url,_ in self.http.calls))
        self.assertEqual(self.client.token,'')
    def test_relay_failure_and_expiration_offer_manual(self):
        self.login();self.http.responses=[s.Problem('offline')]*3+[(200,{'ok':True})]
        self.assertTrue(self.client.poll()['pending']);self.assertTrue(self.client.poll()['pending']);self.assertTrue(self.client.poll()['fallback'])
        self.login();self.client.auth['expires']=time.monotonic()-1;self.http.responses=[(200,{'ok':True})]
        self.assertTrue(self.client.poll()['fallback'])
    def test_manual_token_uses_only_mastodon_and_validates_timeline(self):
        self.http.responses=[(200,[])];self.assertTrue(self.client.manual(' manual-token ')['authenticated'])
        self.assertEqual(self.http.calls[0][0],'https://mastodon.social/api/v1/timelines/home?limit=1')
        self.assertEqual(self.client.token,'manual-token')
        self.http.responses=[(200,{'error':'invalid'})]
        with self.assertRaises(s.Problem):self.client.manual('other-token')
        self.assertEqual(self.client.token,'manual-token')
        with self.assertRaises(s.Problem):self.client.manual('bad\nheader')
    def test_rate_limit_stops_retry_requests(self):
        self.http.responses=[s.Problem('rate',429,60)]
        with self.assertRaises(s.Problem):self.client.manual('token')
        with self.assertRaises(s.Problem):self.client.manual('token')
        self.assertEqual(len(self.http.calls),1)
    def test_settings_persist_private_files_and_logout(self):
        self.client.handle({'op':'save_prefs','dark':True,'large':True})
        self.client.handle({'op':'server','server':'example.social'})
        restored=s.Client(self.tmp.name,self.http)
        self.assertTrue(restored.prefs['dark']);self.assertTrue(restored.prefs['large']);self.assertEqual(restored.server,'example.social')
        self.assertEqual(os.stat(restored.directory/'preferences.json').st_mode&0o777,0o600)
        self.assertEqual(os.stat(restored.directory).st_mode&0o777,0o700)
        restored.token='private';restored.handle({'op':'logout'});self.assertEqual(restored.token,'')
    def test_invalid_server_preserves_account(self):
        self.client.token='private'
        for host in ['https://mastodon.social','mastodon.social/','mastodon.social:443','user@mastodon.social','localhost','127.0.0.1']:
            with self.assertRaises(s.Problem):self.client.handle({'op':'server','server':host})
        self.assertEqual(self.client.server,'mastodon.social');self.assertEqual(self.client.token,'private')
    def test_reselecting_current_server_preserves_login_and_offline_cache(self):
        self.client.remember('private')
        self.client.save('timeline-cache.json',{'identity':self.client.cache_identity(),'refreshed':time.time(),'posts':[{'id':'1'}]})
        self.assertEqual(self.client.handle({'op':'server','server':'MASTODON.SOCIAL'}),{'server':'mastodon.social','unchanged':True})
        self.assertEqual(self.client.token,'private')
        self.assertEqual(self.client.load('session.json',{}).get('token'),'private')
        self.assertEqual(self.client.load('timeline-cache.json',{}).get('posts'),[{'id':'1'}])
    def test_feed_pagination_and_html(self):
        self.client.token='private';self.http.responses=[(200,[{'id':'100','account':{'acct':'test','display_name':'Tester'},'content':'<p>Hello &amp; café</p><p>Next</p>','replies_count':2,'reblogs_count':3,'favourites_count':4}])]
        result=self.client.handle({'op':'feed','home':True,'max_id':'101'})
        self.assertEqual(result['posts'][0]['body'],'Hello & café\nNext')
        self.assertEqual([result['posts'][0][key] for key in ('replies','boosts','favourites')],[2,3,4])
        self.assertIn('max_id=101',self.http.calls[0][0]);self.assertEqual(self.http.calls[0][1]['token'],'private')
        with self.assertRaises(s.Problem):self.client.handle({'op':'feed','max_id':'101&evil=1'})
    def test_image_viewer_uses_fresh_post_metadata_without_sending_token_to_media(self):
        from PIL import Image
        data=io.BytesIO();Image.new('RGB',(2,1),(255,0,0)).save(data,format='PNG')
        self.client.token='secret';seen=[]
        self.http.image=lambda url:(seen.append(url) or data.getvalue())
        self.http.responses=[(200,{'media_attachments':[{'type':'image','preview_url':'https://cdn.example/image.png'}]})]
        result=self.client.handle({'op':'image','target':'123','index':0})
        self.assertEqual((result['width'],result['height'],result['count']),(2,1,1))
        self.assertEqual(base64.b64decode(result['pixels']),b'\x00\xf8'*2)
        self.assertEqual(seen,['https://cdn.example/image.png'])
        self.assertEqual(self.http.calls[0][1]['token'],'secret')
        with self.assertRaises(s.Problem):self.client.handle({'op':'image','target':'../x','index':0})
        post=s.posts_from([{'id':'123','account':{},'media_attachments':[{'type':'image'}]}])[0]
        self.assertEqual(post['images'],1);self.assertIn('M View image',post['body'])
    def test_image_orientation_size_limit_and_png_compatibility(self):
        try:
            from PIL import Image
        except ImportError:
            self.skipTest('Pillow required for image decoding')
        self.client.token='private'
        def render(data):
            self.http.image=lambda url:data
            self.http.responses=[(200,{'media_attachments':[{'type':'image','url':'https://cdn.example/image'}]})]
            return self.client.handle({'op':'image','target':'123','index':0})
        for orientation in (1,6,8):
            image=Image.new('RGB',(1200,600),'red');exif=Image.Exif();exif[274]=orientation
            encoded=io.BytesIO();image.save(encoded,format='JPEG',exif=exif)
            result=render(encoded.getvalue());w,h=result['width'],result['height']
            self.assertLessEqual(w,320);self.assertLessEqual(h,138)
            self.assertEqual(len(base64.b64decode(result['pixels'])),w*h*2)
            if orientation==1:self.assertGreater(w,h)
            else:self.assertGreater(h,w)
        encoded=io.BytesIO();Image.new('RGB',(100,50),'blue').save(encoded,format='PNG')
        result=render(encoded.getvalue());self.assertEqual((result['width'],result['height']),(100,50))
        encoded=io.BytesIO();Image.new('RGB',(4001,4000)).save(encoded,format='JPEG')
        with self.assertRaises(s.Problem):render(encoded.getvalue())

    def test_compose_constraints_and_direct_post(self):
        with self.assertRaises(s.Problem):self.client.handle({'op':'publish','text':'test'})
        self.client.token='private'
        with self.assertRaises(s.Problem):self.client.handle({'op':'publish','text':'a'*501})
        self.http.responses=[(200,{'id':'1'})]
        self.assertTrue(self.client.handle({'op':'publish','text':'Test fixture'})['published'])
        self.assertEqual(self.http.calls[0][0],'https://mastodon.social/api/v1/statuses')
    def test_saved_login_restart_logout_and_server_change(self):
        self.http.responses=[(200,[])]
        self.client.manual('device-token')
        restored=s.Client(self.tmp.name,self.http)
        self.assertTrue(restored.handle({'op':'prefs'})['authenticated'])
        self.assertEqual(restored.token,'device-token')
        self.assertEqual(os.stat(restored.directory/'session.json').st_mode&0o777,0o600)
        restored.handle({'op':'logout'})
        self.assertFalse((restored.directory/'session.json').exists())
        self.assertEqual(s.Client(self.tmp.name,self.http).token,'')
        self.http.responses=[(200,[])]
        restored.manual('other-token');restored.handle({'op':'server','server':'example.social'})
        self.assertEqual(s.Client(self.tmp.name,self.http).token,'')
    def test_search_warning_reply_and_boost_target(self):
        self.client.token='token'
        obj={'id':'88','account':{'acct':'mira@example.social','display_name':'Mira'},'visibility':'private','spoiler_text':'Sensitive','content':'<p>Hidden text</p>','reblogged':False}
        wrapper={'id':'99','reblog':obj}
        self.http.responses=[(200,{'statuses':[wrapper]})]
        post=self.client.handle({'op':'search','query':'cats & dogs'})['posts'][0]
        self.assertIn('q=cats+%26+dogs',self.http.calls[-1][0]);self.assertEqual(post['warning'],'Sensitive');self.assertEqual(post['body'],'Hidden text')
        self.assertEqual(post['target'],'88');self.assertEqual(post['visibility'],'private')
        self.http.responses=[(200,{'id':'4'})]
        self.client.handle({'op':'publish','text':'@mira@example.social hi','reply_to':'88','visibility':'private'})
        form=self.http.calls[-1][1]['form'];self.assertEqual(form['in_reply_to_id'],'88');self.assertEqual(form['visibility'],'private')
        self.http.responses=[(200,{'reblogged':True,'reblogs_count':8})]
        self.assertTrue(self.client.handle({'op':'boost','target':'88'})['boosted'])
        self.assertTrue(self.http.calls[-1][0].endswith('/statuses/88/reblog'))
        with self.assertRaises(s.Problem):self.client.handle({'op':'boost','target':'88/evil'})
        self.http.responses=[(200,{'reblogged':False,'reblogs_count':7})]
        self.client.handle({'op':'boost','target':'88','undo':True});self.assertTrue(self.http.calls[-1][0].endswith('/unreblog'))
        self.http.responses=[s.Problem('denied',403)]
        with self.assertRaisesRegex(s.Problem,'permission'):self.client.handle({'op':'search','query':'cats'})
    def test_logout_write_failure_does_not_claim_success(self):
        self.client.token='token'
        from unittest.mock import patch
        with patch.object(s.Path,'unlink',side_effect=OSError('read only')):
            with self.assertRaises(s.Problem):self.client.handle({'op':'logout'})
        self.assertEqual(self.client.token,'token')
    def test_no_redirects(self):
        self.assertIsNone(s.NoRedirect().redirect_request(None,None,302,'',{},'https://elsewhere.test'))
if __name__=='__main__':unittest.main()

class V03Tests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.http=FakeHttp();self.client=s.Client(self.temp.name,self.http);self.client.token='test'
    def tearDown(self):self.temp.cleanup()
    def test_thread_combines_context(self):
        self.http.responses=[(200,{'id':'2','content':'middle'}),(200,{'ancestors':[{'id':'1'}],'descendants':[{'id':'3'}]})]
        result=self.client.handle({'op':'thread','target':'2'})
        self.assertEqual([p['id'] for p in result['posts']],['1','2','3'])
    def test_account_search_and_follow(self):
        self.http.responses=[(200,{'accounts':[{'id':'4','acct':'tester','display_name':'Tester','note':'<p>Hi</p>'}]}),(200,{'following':True})]
        self.assertEqual(self.client.handle({'op':'account_search','query':'tester'})['accounts'][0]['note'],'Hi')
        self.assertTrue(self.client.handle({'op':'follow','target':'4'})['following'])
    def test_edit_requires_ownership_and_preserves_media(self):
        self.http.responses=[(200,{'id':'1'}),(200,{'account':{'id':'2'}})]
        with self.assertRaises(s.Problem):self.client.handle({'op':'delete','target':'42'})
        self.assertFalse(any(c[1].get('method')=='DELETE' for c in self.http.calls))
        self.http.responses=[(200,{'id':'1'}),(200,{'account':{'id':'1'},'poll':{'id':'1'}})]
        with self.assertRaises(s.Problem):self.client.handle({'op':'edit','target':'42','text':'Updated','warning':''})
    def test_edit_preserves_attachments_and_warning(self):
        post={'account':{'id':'1'},'media_attachments':[{'id':'10'},{'id':'11'}], 'language':'en','sensitive':False}
        self.http.responses=[(200,{'id':'1'}),(200,post),(200,{'id':'42'})]
        self.assertTrue(self.client.handle({'op':'edit','target':'42','text':'Fixed text','warning':'Spoiler'})['edited'])
        request=self.http.calls[-1][1]
        self.assertEqual(request['method'],'PUT')
        self.assertEqual(request['form']['media_ids[]'],['10','11'])
        self.assertEqual(request['form']['spoiler_text'],'Spoiler')
        self.assertEqual(request['form']['language'],'en')
    def test_profile_response_uses_distinct_account_id(self):
        self.http.responses=[(200,{'id':'12','acct':'alice','note':'<p>Hello</p>'}),(200,[{'following':False,'requested':True}])]
        profile=self.client.handle({'op':'profile','target':'12'})
        self.assertEqual(profile['account_id'],'12')
        self.assertTrue(profile['requested'])
        self.assertNotIn('id',profile)
    def test_test_and_release_storage_are_separate(self):
        from unittest.mock import patch
        with patch.dict(os.environ,{'M_POCKET_TEST':'1'}):
            isolated=s.Client(self.temp.name,self.http)
            isolated.remember('test-token')
        self.assertEqual(isolated.directory.name,'m-pocket-test')
        self.assertEqual(s.Client(self.temp.name,self.http).token,'')
    def test_notification_and_favorites(self):
        self.http.responses=[(200,[{'type':'mention','account':{'acct':'alice'},'status':{'id':'4','content':'<p>Hello</p>'}}]),(200,[{'id':'4'}])]
        self.assertEqual(self.client.handle({'op':'notifications'})['notifications'][0]['body'],'Hello')
        self.assertEqual(self.client.handle({'op':'favourites'})['posts'][0]['id'],'4')
    def test_theme_color_and_isolation(self):
        self.client.handle({'op':'save_prefs','color':2,'dark':True,'reduce_animations':True})
        self.assertTrue(self.client.prefs['reduce_animations'])
        self.assertEqual(s.Client(self.temp.name,self.http).prefs['color'],2)
        with self.assertRaises(s.Problem):self.client.handle({'op':'save_prefs','color':9})

class OfflineCacheTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.http=FakeHttp();self.client=s.Client(self.tmp.name,self.http);self.client.token='token-one'
    def tearDown(self):self.tmp.cleanup()
    def test_offline_cache_preserves_visibility_and_is_account_scoped(self):
        self.http.responses=[(200,[{'id':'123','visibility':'private','account':{'acct':'alice'},'content':'private'}])]
        self.client.handle({'op':'feed','home':True})
        self.http.responses=[s.Problem('Connection failed. Check Wi-Fi and try again.')]
        result=self.client.handle({'op':'feed','home':True})
        self.assertTrue(result['offline']);self.assertEqual(result['posts'][0]['visibility'],'private');self.assertTrue(result['refreshed'])
        self.client.token='token-two';self.http.responses=[s.Problem('Connection failed. Check Wi-Fi and try again.')]
        with self.assertRaises(s.Problem):self.client.handle({'op':'feed','home':True})
    def test_stale_and_logout_clear_cache(self):
        self.http.responses=[(200,[{'id':'1','account':{},'content':'x'}])];self.client.handle({'op':'feed','home':True})
        cache=self.client.load('timeline-cache.json',{});cache['refreshed']=time.time()-s.CACHE_MAX_AGE-1;self.client.save('timeline-cache.json',cache)
        self.http.responses=[s.Problem('Connection failed. Check Wi-Fi and try again.')]
        with self.assertRaises(s.Problem):self.client.handle({'op':'feed','home':True})
        self.assertFalse((self.client.directory/'timeline-cache.json').exists())
        self.client.handle({'op':'logout'});self.assertFalse((self.client.directory/'timeline-cache.json').exists())
    def test_cache_is_bounded_and_does_not_mask_http_errors(self):
        self.http.responses=[(200,[{'id':str(i),'account':{},'content':'x'} for i in range(30)])];self.client.handle({'op':'feed','home':True})
        self.assertEqual(len(self.client.load('timeline-cache.json',{})['posts']),s.CACHE_MAX_POSTS)
        self.http.responses=[s.Problem('Server returned HTTP 401.',401)]
        with self.assertRaises(s.Problem):self.client.handle({'op':'feed','home':True})

    def test_focus_setting_is_persistent(self):
        self.client.handle({'op':'save_prefs','focus':True})
        self.assertTrue(s.Client(self.tmp.name,self.http).prefs['focus'])
    def test_bookmark_action_is_explicit(self):
        self.http.responses=[(200,{'bookmarked':True})]
        self.assertTrue(self.client.handle({'op':'bookmark','target':'12'})['bookmarked'])
        self.assertTrue(self.http.calls[-1][0].endswith('/12/bookmark'))
        self.assertEqual(self.http.calls[-1][1]['method'],'POST')
    def test_failed_image_download_propagates_cleanly(self):
        self.http.responses=[(200,{'media_attachments':[{'type':'image','url':'https://cdn.example/image.png'}]})]
        def fail(url):raise s.Problem('Could not load image.')
        self.http.image=fail
        with self.assertRaisesRegex(s.Problem,'Could not load image'):self.client.handle({'op':'image','target':'123','index':0})
    def test_changing_server_removes_cached_private_posts(self):
        self.http.responses=[(200,[{'id':'9','visibility':'direct','account':{},'content':'private'}])]
        self.client.handle({'op':'feed','home':True})
        self.client.handle({'op':'server','server':'example.social'})
        self.assertFalse((self.client.directory/'timeline-cache.json').exists())
        self.assertEqual(self.client.token,'')

class ProfileAndOfflineSettingsTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.http=FakeHttp();self.client=s.Client(self.tmp.name,self.http);self.client.token='test-token'
    def tearDown(self):self.tmp.cleanup()
    def test_profile_counts_and_bounded_recent_posts(self):
        account={'id':'12','acct':'alice','note':'<p>Hi</p>','followers_count':23,'following_count':8,'statuses_count':42}
        self.http.responses=[(200,account),(200,[{'following':True}]),(200,[{'id':'50','account':{'id':'12','acct':'alice'},'content':'Hello'}])]
        profile=self.client.handle({'op':'profile','target':'12'})
        self.assertEqual((profile['followers_count'],profile['following_count'],profile['statuses_count']),(23,8,42))
        result=self.client.handle({'op':'profile_posts','target':'12'})
        self.assertEqual(result['posts'][0]['id'],'50');self.assertIn('/accounts/12/statuses?limit=20',self.http.calls[-1][0])
        with self.assertRaises(s.Problem):self.client.handle({'op':'profile_posts','target':'../other'})
    def test_missing_profile_counts_are_not_invented(self):
        self.http.responses=[(200,{'id':'12','acct':'alice'}),(200,[{}])]
        result=self.client.handle({'op':'profile','target':'12'});self.assertIsNone(result['followers_count'])
    def test_offline_settings_disable_purges_and_stays_disabled(self):
        self.http.responses=[(200,[{'id':'9','visibility':'private','account':{},'content':'test'}])]
        self.client.handle({'op':'feed','home':True});self.assertEqual(self.client.handle({'op':'cache_info'})['count'],1)
        self.client.handle({'op':'save_prefs','cache_enabled':False})
        self.assertFalse((self.client.directory/'timeline-cache.json').exists());self.assertFalse(self.client.handle({'op':'cache_info'})['enabled'])
        self.http.responses=[(200,[{'id':'10'}])];self.client.handle({'op':'feed','home':True})
        self.assertFalse((self.client.directory/'timeline-cache.json').exists())
        self.assertFalse(s.Client(self.tmp.name,self.http).prefs['cache_enabled'])
    def test_clear_cache_only_clears_this_app_cache(self):
        self.client.save('timeline-cache.json',{'identity':self.client.cache_identity(),'refreshed':time.time(),'posts':[{'id':'1'}]})
        self.client.save('preferences.json',{'server':'mastodon.social'})
        self.assertTrue(self.client.handle({'op':'clear_cache'})['cleared'])
        self.assertTrue((self.client.directory/'preferences.json').exists());self.assertFalse((self.client.directory/'timeline-cache.json').exists())
