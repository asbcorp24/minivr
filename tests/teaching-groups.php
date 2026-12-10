<?php
require_once __DIR__.'/../src/teaching-groups.php';
$db=new PDO('sqlite::memory:',null,null,[PDO::ATTR_ERRMODE=>PDO::ERRMODE_EXCEPTION,PDO::ATTR_DEFAULT_FETCH_MODE=>PDO::FETCH_ASSOC]);
groupsSchema($db);
function check($ok):void {if(!$ok)throw new RuntimeException('Assertion failed');}
function denied(callable $f):void {try{$f();}catch(RuntimeException $e){return;}throw new LogicException('Expected rejection');}
$a=['id'=>1,'role'=>'teacher'];$b=['id'=>2,'role'=>'teacher'];
groupAction($db,$a,['action'=>'create','name'=>'10A']);
groupAction($db,$b,['action'=>'create','name'=>'10A']);
denied(fn()=>groupAction($db,$b,['action'=>'delete','group_id'=>'1']));
denied(fn()=>groupAction($db,['id'=>3,'role'=>'student'],['action'=>'create','name'=>'Forbidden']));
groupAction($db,$a,['action'=>'register','group_id'=>'1','username'=>'test_student_123','display_name'=>'Student','password'=>'test-password-123','role'=>'admin']);
$u=$db->query('SELECT * FROM users')->fetch();
check($u['role']==='student'&&password_verify('test-password-123',$u['password_hash']));
check((int)$db->query('SELECT COUNT(*) FROM teaching_members')->fetchColumn()===1);
denied(fn()=>groupAction($db,$a,['action'=>'move','group_id'=>'1','target_id'=>'2','student_id'=>(string)$u['id']]));
groupAction($db,$a,['action'=>'delete','group_id'=>'1']);
check((int)$db->query('SELECT COUNT(*) FROM teaching_members')->fetchColumn()===0);
check((int)$db->query('SELECT COUNT(*) FROM users')->fetchColumn()===1);
$token=bin2hex(random_bytes(32));
$db->prepare('INSERT INTO student_tokens(token_hash,user_id,session_version,created_at) VALUES(?,?,?,?)')->execute([hash('sha256',$token),$u['id'],$u['session_version'],time()]);
$_SERVER['SCRIPT_NAME']='/api/student.php';
authClearBearer();
$_SERVER['REDIRECT_HTTP_AUTHORIZATION']='Bearer '.$token;
check((int)authCurrent($db)['id']===(int)$u['id']);
authClearBearer();
$_SERVER['HTTP_X_MINIVR_AUTHORIZATION']='Bearer '.$token;
check((int)authCurrent($db)['id']===(int)$u['id']);
$_SERVER['SCRIPT_NAME']='/api/group-lesson.php';
check((int)authCurrent($db)['id']===(int)$u['id']);
$db->prepare('UPDATE users SET session_version=session_version+1 WHERE id=?')->execute([$u['id']]);
check(authCurrent($db)===null);
authClearBearer();
check(authBearerHeader()==='');
echo "Teaching groups and bearer authorization OK\n";
