
#include "ThrowWeponCharacter.h"
#include "ThrowWeponGameState.h"
#include "ThrowWeponGameMode.h"
#include "ThrowWeponPlayerState.h"
#include "Camera/CameraComponent.h"
#include "Net/UnrealNetwork.h"
#include "GameFramework/SpringArmComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Engine/DamageEvents.h"
#include "DrawDebugHelpers.h"
#include "EnhancedInputComponent.h"
#include "InputActionValue.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ThrowWeponGameInstance.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Kismet/GameplayStatics.h"
#include "Blueprint/UserWidget.h"

DEFINE_LOG_CATEGORY(LogTemplateCharacter);

// ---------------------------------------------------------
// コンストラクタ（カメラとカプセルコンポーネントの初期化）
// ---------------------------------------------------------
AThrowWeponCharacter::AThrowWeponCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	bReplicates = true;
	SetReplicateMovement(true);

	// カプセルサイズの設定
	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.0f);

	// カメラブーム（スプリングアーム）の生成と初期化
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 400.0f;
	CameraBoom->bUsePawnControlRotation = true;

	// フォローカメラの生成と初期化
	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	GetCharacterMovement()->AirControl = 0.2f;                 // 空中で踏ん張りすぎない
	GetCharacterMovement()->BrakingDecelerationFalling = 0.0f; // 吹っ飛んだ勢いが空中で減衰しないようにする

	// 最初は生きている状態にする
	bIsDead = false;
	Health = MaxHealth;
}



// ---------------------------------------------------------
// インプット初期化・バインド処理
// ---------------------------------------------------------
void AThrowWeponCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		if (JumpAction)
		{
			EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &AThrowWeponCharacter::DoJumpStart);
			EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Completed, this, &AThrowWeponCharacter::DoJumpEnd);
		}

		if (MoveAction)
		{
			EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AThrowWeponCharacter::Move);
		}

		if (LookAction)
		{
			EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &AThrowWeponCharacter::Look);
		}

		if (MouseLookAction)
		{
			EnhancedInputComponent->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &AThrowWeponCharacter::Look);
		}
	}

	// Kキーを押したら死亡処理を実行する
	PlayerInputComponent->BindKey(
		EKeys::K,
		IE_Pressed,
		this,
		&AThrowWeponCharacter::DieByButton
	);
}

void AThrowWeponCharacter::Move(const FInputActionValue& Value)
{
	FVector2D MovementVector = Value.Get<FVector2D>();
	DoMove(MovementVector.X, MovementVector.Y);
}

void AThrowWeponCharacter::Look(const FInputActionValue& Value)
{
	FVector2D LookAxisVector = Value.Get<FVector2D>();
	DoLook(LookAxisVector.X, LookAxisVector.Y);
}

void AThrowWeponCharacter::DoMove(float Right, float Forward)
{
	if (Controller != nullptr)
	{
		const FRotator Rotation = Controller->GetControlRotation();
		const FRotator YawRotation(0, Rotation.Yaw, 0);

		const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
		const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

		AddMovementInput(ForwardDirection, Forward);
		AddMovementInput(RightDirection, Right);
	}
}

void AThrowWeponCharacter::DoLook(float Yaw, float Pitch)
{
	if (Controller != nullptr)
	{
		AddControllerYawInput(Yaw);
		AddControllerPitchInput(Pitch);
	}
}




void AThrowWeponCharacter::DoJumpStart()
{
	Jump();
}

void AThrowWeponCharacter::DoJumpEnd()
{
	StopJumping();
}

void AThrowWeponCharacter::Multicast_PlayDamageEffect_Implementation()
{
	// ダメージエフェクトを再生
	if (DamageEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAttached(
			DamageEffect,
			GetRootComponent(),
			NAME_None,
			FVector(0.0f, 0.0f, -50.0f),
			FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			true
		);
	}

	// ダメージ音を再生
	if (DamageSound)
	{
		UGameplayStatics::PlaySoundAtLocation(
			this,
			DamageSound,
			GetActorLocation()
		);
	}
}


// ---------------------------------------------------------
// 死亡時のマルチキャスト処理
// ---------------------------------------------------------
void AThrowWeponCharacter::Multicast_OnDeath_Implementation()
{
	// 人間プレイヤーなら入力を無効化
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		DisableInput(PC);
	}
	// AI（敵Bot）なら移動を停止
	else if (GetCharacterMovement())
	{
		GetCharacterMovement()->DisableMovement();
	}

	if (DeathEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			GetWorld(),
			DeathEffect,
			GetActorLocation(),
			GetActorRotation()
		);
	}

	// 死亡音
	if (DeathSound)
	{
		UGameplayStatics::PlaySoundAtLocation(
			this,
			DeathSound,
			GetActorLocation()
		);
	}
}

// ---------------------------------------------------------
// ダメージ & ノックバック処理
// ---------------------------------------------------------
float AThrowWeponCharacter::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	// 追加：自分の投げた武器・自分の攻撃（Kキー自害ボタンを除く）による自爆を完全に無効化
	if (DamageCauser != this)
	{
		// 1. 攻撃者(EventInstigator)が自分自身のControllerである場合
		if (EventInstigator != nullptr && EventInstigator == GetController())
		{
			return 0.0f;
		}

		// 2. EventInstigatorが未設定(None)でも、武器(DamageCauser)のOwnerやInstigatorが自分である場合
		if (DamageCauser != nullptr)
		{
			if (DamageCauser->GetOwner() == this || DamageCauser->GetOwner() == GetController() || DamageCauser->GetInstigator() == this)
			{
				return 0.0f;
			}
		}
	}

	float ActualDamage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);

	UE_LOG(LogTemp, Warning, TEXT("★★★ TakeDamage呼ばれた ★★★"));
	UE_LOG(LogTemp, Warning, TEXT("Damage = %f / HP = %f"), DamageAmount, Health);

	if (ActualDamage > 0.0f)
	{
		if (EventInstigator && EventInstigator != GetController())
		{
			LastInstigator = EventInstigator;
		}


		if (HasAuthority())
		{
			ClientShowDamageEffect();
		}
		Health = FMath::Clamp(Health - ActualDamage, 0.0f, MaxHealth);

		// 生存している場合だけダメージ演出を再生
		if (Health > 0.0f)
		{
			Multicast_PlayDamageEffect();
		}

		// 1. 被弾方向の計算
		FVector HitDirection = GetActorForwardVector() * -1.0f;
		if (DamageCauser)
		{
			HitDirection = (GetActorLocation() - DamageCauser->GetActorLocation()).GetSafeNormal();
		}

		// 2. 慣性のリセット（奈落落下の時は落下速度を止めない）
		if (DamageCauser && GetCharacterMovement())
		{
			GetCharacterMovement()->StopMovementImmediately();
		}

		// 3. アイテムからノックバック基本値の取得
		float BaseKnockback = 800.0f;
		if (DamageCauser)
		{
			if (FProperty* Prop = DamageCauser->GetClass()->FindPropertyByName(TEXT("KnockbackForce")))
			{
				if (FNumericProperty* NumProp = CastField<FNumericProperty>(Prop))
				{
					void* ValuePtr = NumProp->ContainerPtrToValuePtr<void>(DamageCauser);
					BaseKnockback = static_cast<float>(NumProp->GetFloatingPointPropertyValue(ValuePtr));
				}
			}
		}

		UE_LOG(LogTemp, Warning, TEXT("[Knockback Fix] DamageCauser: %s | BaseKnockback: %f"),
			DamageCauser ? *DamageCauser->GetName() : TEXT("NULL"), BaseKnockback);

		// プレイヤー操作以外のキャラ（敵Bot）は吹っ飛び3倍
		if (!IsPlayerControlled())
		{
			BaseKnockback *= 3.0f;
		}

		// 4. 生存 / 死亡によるノックバックと処理の分岐
		if (Health <= 0.0f)
		{
			if (!bIsDead)
			{
				bIsDead = true;

				AThrowWeponPlayerState* ThrowPlayerState = GetPlayerState<AThrowWeponPlayerState>();
				AThrowWeponGameMode* ThrowGameMode = GetWorld()->GetAuthGameMode<AThrowWeponGameMode>();

				if (ThrowPlayerState)
				{
					ThrowPlayerState->AddDeath();
				}

				if (EventInstigator)
				{
					AThrowWeponPlayerState* AttackerPlayerState = EventInstigator->GetPlayerState<AThrowWeponPlayerState>();
					if (AttackerPlayerState)
					{
						AttackerPlayerState->AddKill();

						// 倒したプレイヤーのPlayerStateを取得
						AThrowWeponPlayerState* KillerPS =
							LastInstigator
							? LastInstigator->GetPlayerState<AThrowWeponPlayerState>()
							: nullptr;

						// 倒されたプレイヤーのPlayerStateを取得
						AThrowWeponPlayerState* VictimPS =
							GetPlayerState<AThrowWeponPlayerState>();

						// GameStateを取得
						AThrowWeponGameState* ThrowGameState =
							GetWorld()->GetGameState<AThrowWeponGameState>();

						// 両方の名前が取得できたら全員に通知
						if (KillerPS && VictimPS && ThrowGameState)
						{
							ThrowGameState->Multicast_ShowKillLog(
								KillerPS->PlayerName,
								VictimPS->PlayerName
							);
						}
					}
				}

				LastInstigator = nullptr;

				// 攻撃（DamageCauserあり）で死んだ時だけトドメの特大吹っ飛びを実行する
				if (DamageCauser || EventInstigator)
				{
					// HitDirection が取れていない場合は攻撃者の位置から計算
					if (!DamageCauser && EventInstigator && EventInstigator->GetPawn())
					{
						HitDirection = (GetActorLocation() - EventInstigator->GetPawn()->GetActorLocation()).GetSafeNormal();
					}

					// 速度が速すぎて画面外にワープしないよう上限（例: 2200?2800）を設ける
					float FatalSpeed = FMath::Clamp(BaseKnockback * 2.2f, 1500.0f, 2600.0f);

					// 上方向成分（Z: 0.8f）を強めにして、放物線を描いて高く飛ぶようにする
					FVector FatalKnockback = (HitDirection + FVector(0.f, 0.f, 0.8f)).GetSafeNormal() * FatalSpeed;

					// 死亡時だけ重力を少し軽くすると、さらに吹っ飛びの軌跡が目で追いやすくなる
					if (GetCharacterMovement())
					{
						GetCharacterMovement()->GravityScale = 0.6f;
					}

					LaunchCharacter(FatalKnockback, true, true);
				}

				Multicast_OnDeath();

				AController* PlayerController = GetController();
				if (PlayerController && IsPlayerControlled())
				{
					FTimerHandle RespawnTimer;
					if (UWorld* World = GetWorld())
					{
						World->GetTimerManager().SetTimer(
							RespawnTimer,
							[ThrowGameMode, PlayerController]()
							{
								if (IsValid(ThrowGameMode) && IsValid(PlayerController))
								{
									ThrowGameMode->RespawnPlayer(PlayerController);
								}
							},
							3.0f,
							false
						);
					}
				}
			}
		}
		else
		{
			FVector KnockbackVelocity = (HitDirection + FVector(0.f, 0.f, 0.35f)).GetSafeNormal() * BaseKnockback;
			LaunchCharacter(KnockbackVelocity, true, true);
		}
	}

	return ActualDamage;
}

// ---------------------------------------------------------
// ライン判定処理（コンバット）
// ---------------------------------------------------------
bool AThrowWeponCharacter::PerformLineTrace(FHitResult& OutHitResult, float TraceDistance)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	FVector Start;
	FRotator Rotation;

	if (FollowCamera)
	{
		Start = FollowCamera->GetComponentLocation();
		Rotation = FollowCamera->GetComponentRotation();
	}
	else
	{
		Start = GetActorLocation();
		Rotation = GetActorRotation();
	}

	FVector End = Start + (Rotation.Vector() * TraceDistance);

	FCollisionQueryParams QueryParams;
	QueryParams.AddIgnoredActor(this);

	bool bHit = World->LineTraceSingleByChannel(
		OutHitResult,
		Start,
		End,
		ECC_Visibility,
		QueryParams
	);

	if (bHit && OutHitResult.GetActor() != nullptr)
	{
		return true;
	}

	OutHitResult = FHitResult();
	return false;
}

void AThrowWeponCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// Health 変数をネットワーク同期対象として登録
	DOREPLIFETIME(AThrowWeponCharacter, Health);
}

void AThrowWeponCharacter::FellOutOfWorld(const UDamageType& dmgType)
{
	// サーバー側で、生存中の場合は死亡処理を実行
	if (HasAuthority() && !bIsDead)
	{
		FDamageEvent DamageEvent;

		TakeDamage(
			Health > 0.0f ? Health : 100.0f,
			DamageEvent,
			LastInstigator,
			nullptr
		);
	}
}

// Kキーで自分にダメージを与える処理
void AThrowWeponCharacter::DieByButton()
{
	UE_LOG(LogTemp, Warning, TEXT("K入力：現在HP = %f"), Health);

	TakeDamage(
		Health + 1.0f,
		FDamageEvent(),
		GetController(),
		this
	);
}

void AThrowWeponCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// 自分が操作しているキャラクターだけ処理する
	if (IsLocallyControlled() && !bHasSentPlayerName)
	{
		// GameInstanceを取得する
		UThrowWeponGameInstance* GameInstance =
			Cast<UThrowWeponGameInstance>(GetGameInstance());

		if (GameInstance && !GameInstance->MyPlayerName.IsEmpty())
		{
			// PlayerStateを取得する
			AThrowWeponPlayerState* ThrowPlayerState =
				GetPlayerState<AThrowWeponPlayerState>();

			if (ThrowPlayerState)
			{
				// サーバー側なら直接保存する
				if (HasAuthority())
				{
					ThrowPlayerState->SetPlayerName(
						GameInstance->MyPlayerName
					);
				}
				else
				{
					// クライアントならサーバーへ名前を送信する
					ServerSetPlayerName(GameInstance->MyPlayerName);
				}

				// 送信済みにする
				bHasSentPlayerName = true;
			}
		}
	}

	// サーバー側で生存中、かつ高さ(Z)が -1000.0f 以下になったら奈落即死
	if (HasAuthority() && !bIsDead && GetActorLocation().Z < -1000.0f)
	{
		FDamageEvent DamageEvent;
		TakeDamage(
			Health > 0.0f ? Health : 100.0f,
			DamageEvent,
			LastInstigator,
			nullptr
		);
	}
}

// サーバー側で実行される名前保存処理
void AThrowWeponCharacter::ServerSetPlayerName_Implementation(
	const FString& NewName)
{
	// PlayerStateを取得する
	AThrowWeponPlayerState* ThrowPlayerState =
		GetPlayerState<AThrowWeponPlayerState>();

	if (ThrowPlayerState)
	{
		// 受け取った名前を保存する
		ThrowPlayerState->SetPlayerName(NewName);
	}
}

void AThrowWeponCharacter::IgnoreThrownItemCollision(AActor* ThrownItem)
{
	if (!ThrownItem) return;

	// 1. キャラクターのカプセルとメッシュが、その武器を物理的に無視するようにする
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->IgnoreActorWhenMoving(ThrownItem, true);
	}
	if (USkeletalMeshComponent* CharMesh = GetMesh())
	{
		CharMesh->IgnoreActorWhenMoving(ThrownItem, true);
	}

	// 2. 武器側のすべてのコリジョンコンポーネントも、自分（キャラクター）を物理的に無視するようにする
	TArray<UPrimitiveComponent*> PrimComps;
	ThrownItem->GetComponents<UPrimitiveComponent>(PrimComps);
	for (UPrimitiveComponent* Comp : PrimComps)
	{
		if (Comp)
		{
			Comp->IgnoreActorWhenMoving(this, true);
		}
	}

	// 3. 0.4秒後（自分から完全に離れた後）に衝突無視を解除する（後で拾えるようにするため）
	TWeakObjectPtr<AThrowWeponCharacter> WeakThis(this);
	TWeakObjectPtr<AActor> WeakItem(ThrownItem);

	FTimerHandle IgnoreResetTimer;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			IgnoreResetTimer,
			[WeakThis, WeakItem]()
			{
				if (WeakThis.IsValid() && WeakItem.IsValid())
				{
					if (UCapsuleComponent* Capsule = WeakThis->GetCapsuleComponent())
					{
						Capsule->IgnoreActorWhenMoving(WeakItem.Get(), false);
					}
					if (USkeletalMeshComponent* CharMesh = WeakThis->GetMesh())
					{
						CharMesh->IgnoreActorWhenMoving(WeakItem.Get(), false);
					}

					TArray<UPrimitiveComponent*> Comps;
					WeakItem->GetComponents<UPrimitiveComponent>(Comps);
					for (UPrimitiveComponent* Comp : Comps)
					{
						if (Comp)
						{
							Comp->IgnoreActorWhenMoving(WeakThis.Get(), false);
						}
					}
				}
			},
			0.4f,
			false
		);
	}
}

void AThrowWeponCharacter::ClientShowDamageEffect_Implementation()
{
	if (!DamageEffectWidget && DamageEffectWidgetClass)
	{
		APlayerController* PC = Cast<APlayerController>(GetController());

		if (!PC) return;

		DamageEffectWidget = CreateWidget<UUserWidget>(
			PC,
			DamageEffectWidgetClass
		);

		if (DamageEffectWidget)
		{
			DamageEffectWidget->AddToViewport();
			DamageEffectWidget->SetVisibility(ESlateVisibility::Hidden);
		}
	}

	if (!DamageEffectWidget) return;

	DamageEffectWidget->SetVisibility(ESlateVisibility::Visible);

	GetWorldTimerManager().ClearTimer(DamageEffectTimerHandle);

	GetWorldTimerManager().SetTimer(
		DamageEffectTimerHandle,
		[this]()
		{
			if (DamageEffectWidget)
			{
				DamageEffectWidget->SetVisibility(ESlateVisibility::Hidden);
			}
		},
		0.5f,
		false
	);
}