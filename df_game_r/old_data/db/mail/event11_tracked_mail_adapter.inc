// Included after the exact native journal/letter/postal helpers in DB128.
// Explicit route: this function must return before ordinary insertMailData.
bool HandleEvent11TrackedMail(MySQL*database,SIG_MAILBOX_SEND_NEW_MAIL*payload,
 const SIG_MAILBOX_PERSISTENCE_CONTEXT&context,ENUM_SERVER_GROUP group){
 using namespace event11_tracked_mail;
 bool persisted=false;Completion completion=Failed;
 const Authorization authorization=Authorize(database,context,payload->request);
 uint8_t hash[32]={};bool journal=false,postal=false;
 if(authorization!=Denied&&IsCanonicalDecideMailRequest(payload->request)&&
    ComputeTrackedMailPayloadSha256(payload->request,hash)&&
    Reserve(database,context,hash)&&
    FindExactDecideMailJournal(database,payload->request,context.delivery_token,hash,journal)){
   // The permanent journal outlives physical collection. A terminal feature
   // without it is inconsistent and MUST NOT regenerate a physical reward.
   if(!journal&&authorization==Ready&&
      FindExactDecidePostal(database,payload->request,context.delivery_token,hash,postal)){
     if(!postal){
       (void)InsertTrackedDecideMailData(database,payload,context.delivery_token,hash);
       postal=false;
       if(!FindExactDecidePostal(database,payload->request,context.delivery_token,hash,postal))postal=false;
     }
     if(postal)journal=RecordExactDecideMailJournal(database,payload->request,context.delivery_token,hash);
   }
   // Barrier stays pending/invisible through every preceding uncertain result.
   // Complete's atomic 0->1 owns first notification, independent of bool Marks.
   if(journal&&MarkFeature(database,context,payload->request)){
     completion=Complete(database,context,hash);
     persisted=completion==First||completion==Replay;
   }
 }
 const bool queued=SendResultInternal(persisted?(completion==First?0:ReplayResult(context.consumer)):-1,
   payload->request.receiver_charac_no,group,&context);
 return persisted&&queued;
}

